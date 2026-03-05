/**
 * @file main.cpp
 * @brief 千问实时语音合成 C++ 示例：连接 API，发送文本，将 PCM 保存到文件
 *
 * 运行前请设置环境变量：DASHSCOPE_API_KEY=你的API密钥
 * 输出：output.pcm（24kHz, 单声道, 16bit），可用 ffplay/audacity 等播放或转 WAV
 */

#include "qwen_tts_realtime_client.hpp"
#include <iostream>
#include <fstream>
#include <cstdlib>

int main() {
    // ----- 1. 读取 API Key -----
    const char* key = std::getenv("DASHSCOPE_API_KEY");
    std::string api_key = key ? key : "";
    if (api_key.empty()) {
        std::cerr << "请设置环境变量 DASHSCOPE_API_KEY\n";
        return 1;
    }

    // 北京地域；新加坡地域请用：wss://dashscope-intl.aliyuncs.com/api-ws/v1/realtime?model=qwen3-tts-flash-realtime
    std::string url = "wss://dashscope.aliyuncs.com/api-ws/v1/realtime?model=qwen3-tts-flash-realtime";

    // ----- 2. 创建客户端并配置 -----
    qwen_tts::RealtimeTtsClient client(url, api_key);
    client.set_voice("Cherry");           // 音色：芊悦
    client.set_mode_server_commit();      // 服务端自动分段合成
    client.set_sample_rate(24000);        // 与 API 文档一致

    // 将收到的 PCM 写入文件（也可在回调里送播放器实时播放）
    std::ofstream pcm_file("output.pcm", std::ios::binary);
    client.set_audio_callback([&pcm_file](const void* data, size_t size) {
        pcm_file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    });

    // ----- 3. 连接并发送会话配置 -----
    std::cout << "正在连接...\n";
    if (!client.connect()) {
        std::cerr << "连接失败\n";
        return 1;
    }
    std::cout << "已连接，发送 session.update\n";
    if (!client.update_session()) {
        std::cerr << "update_session 失败\n";
        client.close();
        return 1;
    }

    // ----- 4. 发送文本并结束输入 -----
    client.append_text("你好，这是千问实时语音合成测试。");
    client.finish_session();

    // ----- 5. 阻塞直到收到全部音频并会话结束 -----
    std::cout << "等待音频流...\n";
    client.run_until_finished();
    client.close();
    pcm_file.close();

    std::cout << "完成。PCM 已保存到 output.pcm（24kHz, 单声道, 16bit）\n";
    return 0;
}
