# External components and build contract

This is a source release of the application, custom logic and host. No FPGA or firmware binaries are distributed. The [inventory](external.sha256) records the relative paths and SHA-256 fingerprints of the omitted production inputs. It is an identification aid, not a download list or a grant of rights.

| Component | How to supply it |
|---|---|
| Quartus II 13.0, Cyclone IV device support, Nios II EDS, HAL and simulation libraries | Use a licensed installation from [Altera](https://www.altera.com/) or an authorized archive. Check the release and device support locally. |
| Exact integrated SoC | Obtain an authorized copy of the **production** synthesis subtree from the design owner. Place it at `hardware/quartus/s5/qsys/generated/synthesis/`. The QIP instantiates Nios II, Avalon, SDRAM, UART, timer, program memory and vendor primitives, and references the custom RTL. The final generated fabric was edited by hand. A stock Qsys regeneration will not recreate the routing, ASMI connections, removed debug peripherals or performance interface. |
| BSP and application linker script | Restore the matching Nios II HAL BSP under `software/nios2/s5/bsp/` and the matching `software/nios2/s5/app/linker.x` from a licensed build. Keep vendor notices. Check reset 0x0000, exception 0x0020, 32 KiB program RAM, IRQ map, SDRAM workspace and stack assertions. Do not substitute a stock linker layout. |
| Python dependencies | Install [requirements.txt](../requirements.txt) into a local environment. Qt for Python, shiboken, NumPy, Pillow and pySerial retain their own terms. No wheels, interpreter, drivers, IDE settings or toolchains are bundled. |
| Images | Use an authorized aligned pair. The [DeepPCB source project](https://github.com/tangsanli5201/DeepPCB) is the provenance of the evaluation set. Obtain applicable permissions separately. No images, crops, masks, original annotations, per-box coordinates, raw reports or data-bearing fixtures are redistributed. |

## With all licensed inputs present

From the repository root in Windows PowerShell, set `ALTERA_13` to the installation parent containing `quartus` and `nios2eds`. Keep local restores out of Git.

```powershell
python tools/verify_external.py
python tools/build.py bsp
python tools/build.py hardware
```

The hardware step builds the application, checks ELF load segments and the static stack reserve, converts the program to a little-endian 32-bit RAM HEX, then invokes the Quartus compile flow for revision `s5`. It does not program a device. The expected outputs are `software/nios2/s5/app/s5.elf` and `hardware/quartus/s5/output_files/s5.sof`. The reference build reused the validated firmware from the software milestone. A fresh toolchain build is not guaranteed to be bit-identical. No clean hardware rebuild was attempted for this publication.

For deployment, independently verify device, pin assignments, 3.3 V configuration interface, RAM initialization, timing and memory map. First validate a temporary SOF with the matching embedded firmware. The accepted board used a Winbond W25Q16 and a partition-limited configuration update. A JIC is a container. Its size does not guarantee a limited erase range. Back up and verify the entire device before any separately authorized persistent deployment.

| Flash range, inclusive | Role |
|---|---|
| 000000–07FFFF | FPGA configuration with CPU program |
| 080000–08FFFF | 44-byte metadata header and padding |
| 090000–0FFFFF | Golden slot |
| 100000–16FFFF | Test slot |
| 170000–1FFFFF | Reserved |

The standalone firmware checks the exact header CRC for sample 00041000. The accepted payload is external. With authorized originals, convert both images to 640 × 640 row-major grayscale bytes. The header starts with ASCII `C1V100041000`, two little-endian uint16 dimensions, then two triples of little-endian uint32 (address, 409600, CRC32), then CRC32 of the first 40 bytes. Expected CRCs are B5229FC4, 29CB1F2F and AB75E579 respectively. The board reads through the configuration interface using SPI command 03h. Keep all integrity checks. A different pair can be used over UART without changing the fixed Flash profile.

## Offline entry points

With Python dependencies and a compatible TCC compiler on PATH (or set `TCC` to its executable), run `python verification/test_protocol.py` for the mock host/firmware tests. For example, the standalone Icarus Verilog checks below require no PCB images. Model timing is synthetic.

```sh
iverilog -g2012 -s credits -o credits.vvp verification/credits.v hardware/quartus/s5/rtl/image_pair_dma/image_pair_dma.v
vvp credits.vvp
iverilog -g2012 -s flash_tb -o flash.vvp verification/flash_tb.v hardware/quartus/s5/rtl/flash_reader.v
vvp flash.vvp
```

## Scope of rights

The [MIT license](../LICENSE) covers the project authors’ original contributions only. Device names and tool references identify dependencies. Vendor software, generated designs, IP, BSP, external data and libraries remain subject to their respective terms. Review all applicable terms before distributing any combined system.
