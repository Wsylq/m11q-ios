# Driver sources

The only staged source is `ArmCpu/ArmCpu.cpp`, the device-owned GICv2 CPU
driver selected by the `ArmCpu` component. It is a build input resolved from
this repository.

The template's staged driver directories for a different board were removed.
They targeted other silicon (a different SoC, Synaptics touch, another GPU and
PMIC) and were never build inputs for m11q. No m11q drivers for eMMC,
display, input, GPU, audio, network or power exist yet; see `porting.toml` for
the honest planned status of each area.

Reusable drivers belong in their own component repositories and are selected
through `board.toml` `[components] include`. Board-specific drivers that must
ship in the boot kit go under `package/` with a `Kit.toml` recipe.
