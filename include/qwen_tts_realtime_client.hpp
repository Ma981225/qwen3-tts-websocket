/**
 * @file qwen_tts_realtime_client.hpp
 * @brief 阿里云千问实时语音合成 WebSocket 客户端（头文件）
 * @see https://help.aliyun.com/zh/model-studio/qwen-tts-realtime
 *
 * 使用步骤：
 *   1. 构造 RealtimeTtsClient(url, api_key)
 *   2. 可选：set_voice / set_mode_* / set_sample_rate / set_audio_callback
 *   3. connect() -> update_session() -> append_text() -> finish_session()
 *   4. run_until_finished() 等待音频流结束
 *   5. close()
 */

#pragma once

#include <string>
#include <functional>
#include <vector>
#include <atomic>
#include <memory>

namespace qwen_tts {

/**
 * 实时 TTS WebSocket 客户端。
 * 通过 WSS 连接阿里云 DashScope 实时语音合成接口，发送文本并接收 PCM 音频流。
 */
class RealtimeTtsClient {
public:
    /** 收到 PCM 数据块时的回调：data 为 16bit 单声道 PCM，size 为字节数 */
    using AudioCallback = std::function<void(const void* data, size_t size)>;

    /**
     * 构造客户端。
     * @param url 完整 WebSocket 地址，需包含 model 参数，例如：
     *   wss://dashscope.aliyuncs.com/api-ws/v1/realtime?model=qwen3-tts-flash-realtime
     * @param api_key 百炼 API Key，可从环境变量 DASHSCOPE_API_KEY 或控制台获取
     */
    RealtimeTtsClient(std::string url, std::string api_key);
    ~RealtimeTtsClient();

    RealtimeTtsClient(const RealtimeTtsClient&) = delete;
    RealtimeTtsClient& operator=(const RealtimeTtsClient&) = delete;

    /** 设置合成音色，如 "Cherry"（芊悦）、"Serena"（苏瑶）、"Ethan"（晨煦）等 */
    void set_voice(std::string voice) { voice_ = std::move(voice); }
    /** 使用 server_commit 模式：仅发送文本，由服务端自动分段与合成时机 */
    void set_mode_server_commit() { mode_ = "server_commit"; }
    /** 使用 commit 模式：需在 append_text 后主动 commit() 才触发合成 */
    void set_mode_commit() { mode_ = "commit"; }
    /** 输出 PCM 采样率，默认 24000（与 API 文档一致） */
    void set_sample_rate(int rate) { sample_rate_ = rate; }
    /** 设置音频回调；每收到一块 PCM 即调用，可用于写文件或实时播放 */
    void set_audio_callback(AudioCallback cb) { audio_callback_ = std::move(cb); }

    /**
     * 建立 WSS 连接并完成握手。
     * @return 是否成功
     */
    bool connect();

    /**
     * 发送 session.update（音色、格式、模式）。
     * 应在 connect() 之后、append_text() 之前调用一次。
     */
    bool update_session();

    /** 追加文本到服务端缓冲区 */
    bool append_text(const std::string& text);
    /** 提交缓冲区（commit 模式下在每段文本后调用） */
    bool commit();
    /** 通知服务端不再有文本输入，结束会话 */
    bool finish_session();

    /**
     * 阻塞直到收到 session.finished 或连接关闭。
     */
    void run_until_finished();

    /** 关闭 WebSocket 连接 */
    void close();

    /** 是否已收到 session.finished */
    bool is_finished() const { return finished_; }
    /** 是否已连接 */
    bool is_connected() const { return connected_; }

private:
    bool send_json(const std::string& json_str);
    void read_loop();
    static std::string make_event_id();

    std::string url_;
    std::string api_key_;
    std::string voice_ = "Cherry";
    std::string mode_ = "server_commit";
    int sample_rate_ = 24000;

    AudioCallback audio_callback_;
    std::atomic<bool> connected_{ false };
    std::atomic<bool> finished_{ false };

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace qwen_tts
