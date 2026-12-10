# xiaozhi-esp32-net（小智 + 网络电台）

> **源码来源：https://github.com/78/xiaozhi-esp32（官方小智源码）**
>
> 本仓库在官方小智（xiaozhi-esp32）源码的基础上，增加了**网络电台/网络播放**功能。
> 以小智源码为主导，将网络播放部分融合进固件，支持 MP3 网络电台播放、断线重连、
> 语音控制（播放/停止/音量）等能力。官方源码的其余部分保持不变。

## 功能说明

- 保留小智官方全部能力：AI 语音对话、屏幕显示、MCP 工具等
- 新增网络播放模块（`components/mini-radio`）：
  - MP3 网络电台播放（HTTP 拉流 + helix MP3 解码 + I2S 输出）
  - 断线自动重连（最多 5 次）
  - 软件音量控制、单声道自动转双声道
  - 与语音对话的音频互斥仲裁（放歌时挂起语音输出）
  - 语音控制接口：`self.radio.play_station` / `self.radio.stop` / `self.radio.set_volume`

## 目录结构

```
components/mini-radio/     网络播放组件（本次新增）
  radio_player.h/cc        播放器主体：HTTP拉流 + I2S输出 + 状态管理
  mp3/                     helix MP3 解码器（从 ESP32AudioI2S 移植，去 Arduino 依赖）
  mini_decoder_base.h      解码器基类（脱离 Arduino Audio 类）
main/                      小智官方源码（新增电台初始化与 MCP 工具注册）
```

## 编译方法

```bash
idf.py set-target esp32s3
idf.py build
```

## 致谢

- 官方项目：[xiaozhi-esp32](https://github.com/78/xiaozhi-esp32)
- MP3 解码内核参考 ESP32AudioI2S 库的 helix 解码实现
