# Board package

`package/` becomes `kits/m11q` in the assembled tree. It is intentionally
empty of build code: no m11q board driver is selected yet.

The format-2 board currently selects only generic components:
`ArmDTPlatform`, `ArmCpu`, `SoftwareAES`, `XnuPrelink` and `DarwinBoot`.
The device-owned `drivers/ArmCpu/ArmCpu.cpp` provides the GICv2 CPU driver.

Future board-specific code, in bring-up order:

1. eMMC/SDHCI block device for `sdhci@7824900` and the userdata GPT window.
2. Firmware framebuffer presentation, then MDP/DSI for the 720x1560
   ILI7807G panel.
3. Ilitek TDDI touch input on `spi3.0` and the button GPIO/PMIC path.
4. PM8953/PMI632 rails needed by eMMC, display and touch.

Add code here only when it has a kit recipe; reusable drivers belong in their
own component repositories.
