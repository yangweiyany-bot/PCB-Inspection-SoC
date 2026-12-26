# PCB Inspection SoC

[中文](README_CN.md) · [Build requirements](docs/BUILD.md) · [Board results](docs/board.csv) · [MIT](LICENSE)

A paired-image PCB inspection system for the AC620 board (Cyclone IV E EP4CE10F17C8, 50 MHz). The FPGA finds connected regions that differ from a reference board. Nios II verifies the inputs, schedules the pipeline and filters the regions. An operator can inspect candidates on a Windows desktop or trigger a fixed inspection with a button after cold boot.

**9.765 s** from an accepted button press to task release. **39.741 ms** from DMA start to hardware completion on the permanent build. Most of the time is spent preparing and checking the images.

> **Source release.** The GUI and custom logic are included. Rebuilding the complete SoC requires the authorized, hand-integrated vendor design, BSP and linker script. They cannot be reconstructed from the project settings alone. See [external inputs](docs/BUILD.md).

![Desktop performance view showing separate Flash and UART measurements](docs/performance.png)

*Original GUI performance screen. Its 39.732 ms is the mean of two temporary-image runs. The [permanent boot capture](docs/permanent.csv) recorded 1,987,058 cycles, or 39.74116 ms.*

## Architecture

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

1. Two aligned 640 × 640 grayscale images enter the [DMA](hardware/quartus/s5/rtl/image_pair_dma/image_pair_dma.v). Four sequential Golden halfwords alternate as a group with four Test halfwords. A reservation is held until both pixels are consumed. In-order responses and four credits hide read latency without increasing FIFO capacity or requiring bursts.
2. [S5_64](hardware/quartus/s5/rtl/s5_front.v) checks each center against the opposite 3 × 3 grayscale envelope in both directions. Residual must exceed 32. The center must respond and at least five of nine neighbors including the center must respond. One dilation produces a 634 × 634 mask.
3. [CCL](hardware/quartus/s5/rtl/connected_component/connected_component.v) uses eight-connectivity, 16 active labels and 256 regions per frame. The original coordinate offset is (+3, +3), applied once. Firmware retains area ≥ 64 pixels and short side ≥ 6 pixels. Labels identify regions, not defect classes.
4. The [local task](software/nios2/s5/app/local.c) validates 256-byte ranges before aligned halfword stores, folds CRC32 in byte order, then independently rereads SDRAM. Local and UART owners are mutually exclusive. A remote report must pass CRC and receive an ACK before unlock.

## Where the time went

| Measurement | Before | After |
|---|---:|---:|
| UART, full readback → verified production transfer | 330.786 s | 146.777 s |
| Autonomous, software changes | 21.597 s | 9.878 s |
| Autonomous, DMA changes | 9.878 s | 9.765 s |
| Hardware window, one → four outstanding reads | 152.512 ms | 39.732 ms |
| Accepted pairs per clock | 5.37% | 20.62% |
| Effective input rate | 2.69 Mpair/s | 10.31 Mpair/s |

The **3.84×** ratio compares only DMA start through CCL completion. The same change saved 113 ms end to end. The [software](gui/008B.csv) and [DMA](gui/008C.csv) tables use separate measurement windows. The final fit used **9,927/10,320 LE** and **44/46 M9K**. Minimum 50 MHz setup/hold slack was +3.055/+0.150 ns. [Quartus results](gui/resources.csv)

## Real-board acceptance

Two independent cold boots and three button-triggered inspections passed with no PC attached. A separate post-boot button run supplied the counter snapshot. Online timing starts at the first status query and ends after report acknowledgement and final status confirmation.

| DeepPCB sample | Transfer | Raw → kept | Firmware task | Online total |
|---|---|---:|---:|---:|
| 00041000 | Both images | 16 → 10 | 40 ms | 148.836 s |
| 50600012 | Both images | 44 → 14 | 43 ms | 148.985 s |
| 50600012 | Verified Golden reuse | 44 → 14 | 43 ms | 77.899 s |
| 20085030 | Both images | 14 → 8 | 40 ms | 149.519 s |

Across three distinct pairs, **74/74 raw regions and 32/32 filtered boxes** matched the software reference in coordinates and area. All four transfers passed integrity and lock checks without retry. Reuse requires an open session, matching identity and a fresh SDRAM CRC under lock.

**Localization remains a limitation.** Against 23 annotated defects, one-to-one matching gave 21, 5 and 0 matches at IoU thresholds 0.10, 0.25 and 0.50. The repeated transfer is excluded. These are three previously used trainval samples. Agreement with the algorithm does not establish inspection accuracy. See the [aggregate results](docs/board.csv).

## Run the desktop

Use Windows and Python 3.13 from the repository root.

```powershell
py -3.13 -m venv gui/.venv
gui/.venv/Scripts/python.exe -m pip install -r requirements.txt
gui/start.cmd
```

Open **性能分析** to inspect archived measurements offline. For a compatible running S501 device, select the CH340 port, click **连接设备**, choose your own matching Golden and Test files, and click **开始实板检测**. The GUI reads local images without resizing. Use **历史记录** or **导出结果** after completion. Keep USB and power connected during transactions. The [host](host/pcb8) uses 115200 baud, 256-byte payloads and stop-and-wait ACKs.

On a provisioned AC620, the FPGA configures from Flash and the embedded RAM image starts Nios II. Wait for LED1 heartbeat, then press S0. LED0 indicates processing, LED2 success and LED3 groups show the candidate count. See [compilation, deployment and tests](docs/BUILD.md). The Flash demo requires the original authorized pair.

## Scope

No raw PCB data, complete device images, debug dumps or proprietary IP are bundled. Future work could evaluate localization on new board sources, document regenerable platform integration and measure camera ingestion. Original contributions are [MIT licensed](LICENSE). External components retain their own terms.
