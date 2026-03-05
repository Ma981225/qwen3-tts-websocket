/**
 * @file qwen_tts_realtime_client.cpp
 * @brief 阿里云千问实时语音合成 WebSocket 客户端实现
 * @see https://help.aliyun.com/zh/model-studio/qwen-tts-realtime
 *
 * 依赖：Boost.Beast（WebSocket+SSL）、OpenSSL、nlohmann/json
 */

#include "qwen_tts_realtime_client.hpp"
#include "base64.hpp"
#include <nlohmann/json.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <boost/asio/strand.hpp>
#include <chrono>
#include <sstream>
#include <thread>

namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
namespace net = boost::asio;
namespace ssl = boost::asio::ssl;
using tcp = boost::asio::ip::tcp;
using json = nlohmann::json;

namespace qwen_tts {

// PIMPL 实现细节：避免在头文件中暴露 Boost/OpenSSL 类型
struct RealtimeTtsClient::Impl {
    std::string host;           // 从 URL 解析出的主机名，如 dashscope.aliyuncs.com
    std::string port = "443";   // 端口，wss 默认为 443
    std::string path;           // 路径+查询串，如 /api-ws/v1/realtime?model=xxx
    net::io_context ioc{ 1 };  // 异步 I/O 上下文（当前实现用同步读写，保留供后续扩展）
    ssl::context ctx{ ssl::context::tlsv12_client };  // TLS 1.2 客户端上下文
    beast::flat_buffer buffer;  // 接收 WebSocket 消息的缓冲区
    using ws_stream_type = websocket::stream<beast::ssl_stream<beast::tcp_stream>>;
    std::unique_ptr<ws_stream_type> ws;  // WebSocket over SSL 流
    std::thread reader_thread;  // 预留：若改为异步读可用
    bool read_loop_running = false;  // 读循环是否在运行，用于安全退出
};

/**
 * 从完整 URL 解析出 host、port、path。
 * 支持 wss:// 与 ws://，例如：
 *   wss://dashscope.aliyuncs.com/api-ws/v1/realtime?model=xxx
 *   -> host=dashscope.aliyuncs.com, port=443, path=/api-ws/v1/realtime?model=xxx
 */
static void parse_url(const std::string& url, std::string& host, std::string& port, std::string& path) {
    std::string u = url;
    if (u.size() >= 6 && u.compare(0, 6, "wss://") == 0)
        u = u.substr(6);
    else if (u.size() >= 5 && u.compare(0, 5, "ws://") == 0)
        u = u.substr(5);
    size_t slash = u.find('/');
    if (slash == std::string::npos) {
        host = u;
        path = "/";
    } else {
        host = u.substr(0, slash);
        path = "/" + u.substr(slash + 1);
    }
    size_t colon = host.find(':');
    if (colon != std::string::npos) {
        port = host.substr(colon + 1);
        host = host.substr(0, colon);
    } else {
        port = (url.compare(0, 6, "wss://") == 0) ? "443" : "80";
    }
}

RealtimeTtsClient::RealtimeTtsClient(std::string url, std::string api_key)
    : url_(std::move(url)), api_key_(std::move(api_key)) {
    impl_ = std::make_unique<Impl>();
    parse_url(url_, impl_->host, impl_->port, impl_->path);
}

RealtimeTtsClient::~RealtimeTtsClient() {
    close();
}

// 生成唯一事件 ID，用于请求与响应的关联（API 要求每条消息带 event_id）
std::string RealtimeTtsClient::make_event_id() {
    auto now = std::chrono::system_clock::now().time_since_epoch();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
    return "event_" + std::to_string(ms);
}

/**
 * 建立 WSS 连接：DNS 解析 -> TCP 连接 -> TLS 握手 -> WebSocket 握手。
 * 握手时在请求头中设置 Authorization: Bearer <api_key>，供服务端鉴权。
 */
bool RealtimeTtsClient::connect() {
    try {
        impl_->ctx.set_default_verify_paths();  // 使用系统默认 CA 证书验证服务端
        impl_->ws = std::make_unique<Impl::ws_stream_type>(impl_->ioc, impl_->ctx);

        // 1) DNS 解析并建立 TCP 连接
        tcp::resolver resolver(impl_->ioc);
        auto const results = resolver.resolve(impl_->host, impl_->port);
        beast::get_lowest_layer(*impl_->ws).connect(results);

        // 2) TLS/SSL 握手（SNI 设置为 host，避免证书校验失败）
        SSL_set_tlsext_host_name(impl_->ws->next_layer().native_handle(), impl_->host.c_str());
        impl_->ws->next_layer().handshake(ssl::stream_base::client);

        // 3) WebSocket 握手：设置超时、并在握手请求中带上 API Key
        impl_->ws->set_option(websocket::stream_base::timeout::suggested(beast::role_type::client));
        impl_->ws->set_option(websocket::stream_base::decorator(
            [this](websocket::request_type& req) {
                req.set(http::field::authorization, "Bearer " + api_key_);
            }));
        impl_->ws->handshake(impl_->host, impl_->path);

        connected_ = true;
        return true;
    } catch (const std::exception& e) {
        (void)e;
        return false;
    }
}

/** 向 WebSocket 服务端发送一条 JSON 文本消息（API 所有请求均为 JSON 文本帧） */
bool RealtimeTtsClient::send_json(const std::string& json_str) {
    if (!impl_->ws || !connected_) return false;
    try {
        impl_->ws->write(net::buffer(json_str));
        return true;
    } catch (...) {
        return false;
    }
}

/**
 * 发送 session.update：配置音色、输出格式（PCM + 采样率）、会话模式。
 * 服务端会回复 session.created 与 session.updated，之后才能发送文本。
 */
bool RealtimeTtsClient::update_session() {
    json j;
    j["type"] = "session.update";
    j["event_id"] = make_event_id();
    j["session"] = {
        { "voice", voice_ },
        { "response_format", "pcm" },
        { "sample_rate", sample_rate_ },
        { "mode", mode_ }
    };
    return send_json(j.dump());
}

/** 追加文本到服务端输入缓冲区（server_commit 模式下可多次 append 后统一由服务端分段合成） */
bool RealtimeTtsClient::append_text(const std::string& text) {
    json j;
    j["type"] = "input_text_buffer.append";
    j["event_id"] = make_event_id();
    j["text"] = text;
    return send_json(j.dump());
}

/** 提交当前缓冲区，触发服务端对已 append 的文本进行合成（仅在 commit 模式下使用） */
bool RealtimeTtsClient::commit() {
    json j;
    j["type"] = "input_text_buffer.commit";
    j["event_id"] = make_event_id();
    return send_json(j.dump());
}

/** 通知服务端不再有新的文本输入，服务端会在当前响应结束后发送 session.finished */
bool RealtimeTtsClient::finish_session() {
    json j;
    j["type"] = "session.finish";
    j["event_id"] = make_event_id();
    return send_json(j.dump());
}

/**
 * 读循环：阻塞读取 WebSocket 消息，解析 JSON，根据 type 分发处理。
 * - session.finished：会话结束，退出循环。
 * - response.audio.delta：解码 Base64 得到 PCM 数据，调用 audio_callback_。
 * - error：视为会话结束并退出。
 * 其他类型（session.created、session.updated、response.done 等）可在此扩展处理。
 */
void RealtimeTtsClient::read_loop() {
    while (connected_ && impl_->read_loop_running && impl_->ws && impl_->ws->is_open()) {
        try {
            impl_->buffer.consume(impl_->buffer.size());
            beast::error_code ec;
            impl_->ws->read(impl_->buffer, ec);
            if (ec) break;

            std::string msg = beast::buffers_to_string(impl_->buffer.data());
            json ev = json::parse(msg);  // 若非法 JSON 会抛异常，被下方 catch 捕获
            std::string type = ev.value("type", "");

            if (type == "session.finished") {
                finished_ = true;
                break;
            }
            // 音频数据：API 返回 Base64 编码的 PCM，解码后交给回调（如写文件或播放）
            if (type == "response.audio.delta" && ev.contains("delta") && audio_callback_) {
                std::string b64 = ev["delta"].get<std::string>();
                std::vector<uint8_t> pcm = detail::base64_decode(b64);
                if (!pcm.empty())
                    audio_callback_(pcm.data(), pcm.size());
            }
            if (type == "error") {
                finished_ = true;
                break;
            }
        } catch (const json::exception&) {
            // 非 JSON 或字段缺失时忽略本条消息，继续读下一条
            continue;
        } catch (...) {
            break;
        }
    }
}

/** 启动读循环并阻塞，直到收到 session.finished 或连接断开 */
void RealtimeTtsClient::run_until_finished() {
    impl_->read_loop_running = true;
    read_loop();
    impl_->read_loop_running = false;
}

/** 关闭 WebSocket 连接并清理状态（析构时也会调用） */
void RealtimeTtsClient::close() {
    connected_ = false;
    impl_->read_loop_running = false;
    if (impl_->ws && impl_->ws->is_open()) {
        beast::error_code ec;
        impl_->ws->close(websocket::close_code::normal, ec);
    }
    impl_->ioc.stop();
}

} // namespace qwen_tts
