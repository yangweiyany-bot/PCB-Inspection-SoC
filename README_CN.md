# 基于 FPGA SoC 软硬件协同的 PCB 缺陷检测系统

[English](README.md) · [构建依赖](docs/BUILD.md) · [实板数据](docs/board.csv) · [MIT](LICENSE)

本项目在 AC620 开发板上比较已对齐的 PCB 标准图和待检图。Cyclone IV E EP4CE10F17C8 以 50 MHz 运行，FPGA 提取差异区域，Nios II 管理图像校验、任务调度和几何筛选。操作员可以在 Windows 上复核候选框，也可以脱离电脑，按键检测预置图像。

永久启动版从按键消抖通过到任务释放实测 **9.765 秒**，其中 DMA 启动至 CCL 完成仅 **39.741 毫秒**。整机的大部分时间花在图像准备和校验上。

> **源码发布范围**涵盖自写 RTL、固件应用层、通信上位机和测试。完整构建还需要获授权的手工集成 SoC、BSP 及链接脚本。仅凭工程配置无法还原。详见[外部依赖清单](docs/external.sha256)。

![实际运行的性能分析页，自主与联机分别计时](docs/performance.png)

截图中的 39.732 ms 为临时配置两轮均值。[永久启动快照](docs/permanent.csv)记录 1,987,058 个周期，即 39.74116 ms。

## 系统架构

```mermaid
flowchart LR
    PC["PySide6 GUI"] <-->|UART 115200| CPU["Nios II · control / CRC"]
    KEY["S0"] --> CPU
    FLASH["W25Q16 · image pair"] -->|ASMI| CPU
    CPU -->|verified writes| RAM["SDRAM · Golden + Test"]
    CPU -->|Avalon-MM control| DMA["DMA · 4 outstanding reads"]
    RAM -->|16-bit words| DMA
    DMA -->|pixel pairs| S5["S5_64 · 3 windows"]
    S5 --> CCL["8-connected CCL"]
    CCL -->|result FIFO| CPU
    CPU -->|status + count| LED["LEDs"]
```

1. [DMA](hardware/quartus/s5/rtl/image_pair_dma/image_pair_dma.v) 分组读取两张 640 × 640 灰度图，连续读 4 个 Golden 半字，再读 4 个 Test 半字。利用同一从设备的有序返回，最多保留 4 笔在途读。配对像素消费完再释放槽位，无需扩大 FIFO 或新增突发控制器。
2. [S5_64 前端](hardware/quartus/s5/rtl/s5_front.v) 双向比较中心像素与另一张图的 3 × 3 灰度包络。残差严格大于 32，中心必须响应，含中心的九点至少五点响应。再膨胀一次，三级有效窗口输出 634 × 634 掩膜。
3. [八连通 CCL](hardware/quartus/s5/rtl/connected_component/connected_component.v) 保留 16 个活跃标签槽和每帧 256 个区域上限。映射到原图时坐标只加一次 (+3, +3)。软件保留面积至少 64 像素、短边至少 6 像素的区域。编号仅标识区域。
4. [自主任务](software/nios2/s5/app/local.c) 按 256 字节块检查地址范围，采用对齐半字搬运和按字节顺序折叠的 CRC32，再独立实读 SDRAM 复扫。按键和联机任务互斥。联机报告校验通过后由主机 ACK 释放任务锁。

## 三阶段性能变化

| 测量范围 | 优化前 | 优化后 |
|---|---:|---:|
| UART 全量回读改为保留校验的正式传输 | 330.786 s | 146.777 s |
| 嵌入式软件优化，自主全程 | 21.597 s | 9.878 s |
| DMA 优化，自主全程 | 9.878 s | 9.765 s |
| 单笔改为四笔在途，硬件窗口 | 152.512 ms | 39.732 ms |
| 有效像素对接收周期占比 | 5.37% | 20.62% |
| 有效吞吐率 | 2.69 Mpair/s | 10.31 Mpair/s |

**3.84 倍**只比较 DMA 启动到 CCL 完成的同一窗口。DMA 改动实际节约整机时间 113 ms。可查阅[软件优化](gui/008B.csv)、[DMA 优化](gui/008C.csv)及[资源与时序](gui/resources.csv)数据。最终占用 **9927/10320 LE、44/46 M9K**，50 MHz 主时钟最小建立和保持余量分别为 +3.055 ns、+0.150 ns。

## 实板验收

无 PC 连接时完成两次独立冷启动、三次按键检测。精确周期来自另一次上电后按键检测的快照。联机计时从首次状态查询到 ACK 后的状态确认，包含串口传输和报告处理。

| DeepPCB 样本 | 传输 | 原始区域 → 筛选框 | 固件任务 | 联机总耗时 |
|---|---|---:|---:|---:|
| 00041000 | 双图上传 | 16 → 10 | 40 ms | 148.836 s |
| 50600012 | 双图上传 | 44 → 14 | 43 ms | 148.985 s |
| 50600012 | 驻留复验 | 44 → 14 | 43 ms | 77.899 s |
| 20085030 | 双图上传 | 14 → 8 | 40 ms | 149.519 s |

三组不同图像的 **74/74 条原始区域、32/32 个筛选框**与软件参考的坐标和面积一致。四轮 CRC、ACK、任务锁检查均通过，零重传。复用要求同一连接、身份一致及锁内重新读取 Golden 并校验 CRC。

**定位精度仍有限。** 三组已使用过的 trainval 样本共 23 个标注缺陷。按 IoU ≥ 0.10、0.25、0.50 一对一匹配，分别命中 21、5、0 个，复用轮不重复统计。软硬件一致性不能代表真实识别准确率。[完整统计](docs/board.csv)

## 启动和部署

在 Windows 仓库根目录使用 Python 3.13。

```powershell
py -3.13 -m venv gui/.venv
gui/.venv/Scripts/python.exe -m pip install -r requirements.txt
gui/start.cmd
```

可离线打开「性能分析」。联机时选择 CH340 串口并连接运行兼容 S501 固件的板卡，分别选择自备的同尺寸标准图和待检图，点击「开始实板检测」。界面不缩放检测输入。完成后可查看历史和导出报告。[通信实现](host/pcb8)采用 115200 波特率、256 字节数据包和停等 ACK。

已部署的开发板从 Flash 自动配置，片上 RAM 初值启动 Nios II。LED1 心跳后短按 S0，LED0 表示处理中，LED2 表示成功，LED3 分组闪烁表示候选数。

完整构建需先按[构建与部署说明](docs/BUILD.md)取得匹配的授权组件，设置 ALTERA_13，依次运行 `python tools/verify_external.py`、`python tools/build.py bsp`、`python tools/build.py hardware`。不得直接重新生成 Qsys 覆盖手工集成层。固定 Flash 演示依赖原始授权图像，仓库不含数据集、Flash 备份、调试转储或厂商 IP。

后续可在新板型上评估框定位、建立可再生成的系统集成流程并评估相机输入。原创部分采用 [MIT](LICENSE)，第三方组件适用各自条款。
