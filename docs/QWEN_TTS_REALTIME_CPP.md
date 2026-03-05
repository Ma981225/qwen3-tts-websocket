# 使用 C++ 调用阿里云千问实时语音合成 API

本文说明如何用 C++ 调用 [阿里云百炼 - 实时语音合成-千问](https://help.aliyun.com/zh/model-studio/qwen-tts-realtime) 的 WebSocket 接口。

## 1. API 概述

- **协议**: WebSocket（`wss://`）
- **地域**:
  - 中国内地（北京）: `wss://dashscope.aliyuncs.com/api-ws/v1/realtime`
  - 国际（新加坡）: `wss://dashscope-intl.aliyuncs.com/api-ws/v1/realtime`
- **鉴权**: 请求头 `Authorization: Bearer <API_KEY>`
- **模型**: 例如 `qwen3-tts-flash-realtime`、`qwen3-tts-instruct-flash-realtime`

API Key 获取：[获取 API Key](https://help.aliyun.com/zh/model-studio/get-api-key)

## 2. 交互流程（server_commit 模式）

1. 建立 WebSocket 连接（带 Bearer Token）。
2. 发送 `session.update`，配置音色、输出格式、`mode: "server_commit"`。
3. 收到 `session.created` / `session.updated`。
4. 多次发送 `input_text_buffer.append` 追加文本。
5. 发送 `session.finish` 表示没有更多文本。
6. 服务端推送 `response.audio.delta`（Base64 编码的 PCM），以及 `response.done`、`session.finished`。
7. 将 `delta` Base64 解码后得到 PCM 音频（如 24kHz 单声道 16bit），可写文件或送播放器。

## 3. 主要事件格式（JSON）

### 客户端发送

| 事件类型 | 说明 | 示例 body |
|----------|------|-----------|
| `session.update` | 更新会话配置 | `{"type":"session.update","session":{"voice":"Cherry","response_format":"pcm","sample_rate":24000,"mode":"server_commit"},"event_id":"event_xxx"} |
| `input_text_buffer.append` | 追加文本 | `{"type":"input_text_buffer.append","text":"你好世界","event_id":"event_xxx"} |
| `input_text_buffer.commit` | 提交缓冲区（commit 模式） | `{"type":"input_text_buffer.commit","event_id":"event_xxx"} |
| `session.finish` | 结束会话输入 | `{"type":"session.finish","event_id":"event_xxx"} |

### 服务端推送

| 事件类型 | 说明 |
|----------|------|
| `session.created` | 会话已创建 |
| `session.updated` | 会话配置已更新 |
| `response.audio.delta` | 音频数据，`delta` 字段为 Base64 编码的 PCM |
| `response.done` | 当前响应完成 |
| `session.finished` | 会话结束 |
| `error` | 错误信息 |

## 4. 工程依赖与编译

- **CMake** 3.14+
- **Boost**（Beast + Asio，用于 WebSocket 与 SSL）
- **OpenSSL**
- **nlohmann/json**（单头文件，已包含在 `third_party` 或通过 FetchContent 获取）

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build .
```

设置环境变量后运行示例（将 `YOUR_API_KEY` 换成真实 Key）：

```bash
set DASHSCOPE_API_KEY=YOUR_API_KEY
qwen_tts_realtime_demo.exe
```

## 5. 使用示例代码

```cpp
#include "qwen_tts_realtime_client.hpp"
#include <iostream>
#include <fstream>

int main() {
    std::string api_key = std::getenv("DASHSCOPE_API_KEY") ? std::getenv("DASHSCOPE_API_KEY") : "sk-xxx";
    std::string url = "wss://dashscope.aliyuncs.com/api-ws/v1/realtime?model=qwen3-tts-flash-realtime";

    qwen_tts::RealtimeTtsClient client(url, api_key);
    client.set_voice("Cherry");
    client.set_mode_server_commit();
    client.set_sample_rate(24000);

    std::ofstream pcm_file("output.pcm", std::ios::binary);
    client.set_audio_callback([&pcm_file](const void* data, size_t size) {
        pcm_file.write(reinterpret_cast<const char*>(data), size);
    });

    if (!client.connect()) {
        std::cerr << "Connect failed\n";
        return 1;
    }

    client.append_text("你好，这是千问实时语音合成测试。");
    client.finish_session();
    client.run_until_finished();

    client.close();
    std::cout << "PCM saved to output.pcm (24kHz, mono, 16bit)\n";
    return 0;
}
```

## 6. 音色与模型

- 常用系统音色：`Cherry`（芊悦）、`Serena`（苏瑶）、`Ethan`（晨煦）等，详见[文档支持的音色](https://help.aliyun.com/zh/model-studio/qwen-tts-realtime#section-voice)。
- 若使用**指令控制**（语气、语速等），请选用模型 `qwen3-tts-instruct-flash-realtime` 并在 `session.update` 中增加 `instructions` 等参数。

## 7. 参考链接

- [实时语音合成-千问 - 阿里云帮助中心](https://help.aliyun.com/zh/model-studio/qwen-tts-realtime)
- [获取 API Key](https://help.aliyun.com/zh/model-studio/get-api-key)
