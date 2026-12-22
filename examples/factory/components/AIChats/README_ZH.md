# AI Chat 接入说明

当前出厂固件在桌面注册 AI Chat 图标。打开后显示等待小智接入。Flash 的 `model` 分区预留给后续语音模型。旧版小智实现仍可在本目录找到，作为移植参考。

## 接入小智

1. 在自己的组件中实现 [AiChatBackend](AiChatBackend.hpp)。`requestStart()` 接受命令后发布 `Connecting`，失败时发布 `Error` 和提示。对话结束后发布 `Idle`。
2. `requestStop()` 应支持重复调用，并发出停止指令。界面在退出或切换时调用它。录音、网络、播放及释放任务在后端自行执行。
3. `snapshot()` 返回并发安全的状态副本。`status` 和 `message` 分别用于短状态和对话内容，支持 UTF-8。
4. 在 [main.cpp](../../main/main.cpp) 注册应用时，将 `AiChat::requestInstance()` 改为 `AiChat::requestInstance(&xiaozhi_backend)`。后端使用静态存储或项目中已有的长期对象。首次注册时即传入该对象。
5. 打开 AI Chat，检查 Talk、Stop、退出释放和再次进入。采用预留模型分区时，随配套固件写入模型。

界面线程调用三个接口。将耗时操作交给后端任务，并通过快照传回结果。
