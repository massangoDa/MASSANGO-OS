# AMD RDNA 4 GPU driver: staged plan

Contributed in PR #1 by anishimura0718-ks; the detection code was
transplanted onto v1.15.50 (the PR branch predated 2048/Paint) and
shipped in v1.15.51, also showing Intel + AMD together on dual-GPU
machines and decoding BAR kinds / command bits.

Target hardware: Radeon RX 9070 (Navi 48, RDNA 4, gfx1201).
PCI ID `1002:7550`; the RX 9070 / 9070 XT / 9070 GRE share this ID and
differ by revision (`0xc3` / `0xc0` / `0xc2`).

## Current state

The `gpu` shell command now detects AMD display devices over PCI config
space (read-only) and prints device/revision, subsystem IDs,
command/status, and BAR0-BAR5. It does not enable MMIO or bus mastering
and does not write any GPU register. Display output still goes through
UEFI GOP.

## Why this is staged

A Vulkan-capable driver is not one feature. On RDNA 4 it needs, in
dependency order:

1. **Kernel foundations**: `ExitBootServices`, interrupt handling
   (IDT/APIC/MSI), a physical memory allocator, and DMA-safe mappings.
   The OS currently runs on UEFI boot services.
2. **PCIe bring-up**: BAR sizing/mapping, MSI-X, Resizable BAR, and
   power-state handling, verified against the `gpu` command output.
3. **Firmware**: PSP (platform security processor) mailbox and loading
   signed firmware blobs (SOS, ASD, TOC, KDB, SPL, SYS_DRV, SOC_DRV,
   INT_UVD, RLC, MEC, MES, IMU, SDMA, VCN, DMCUB, ...), then SMU
   (power management) initialization. Firmware is redistributed by AMD
   for Linux (linux-firmware); licensing must be checked before
   bundling any blob in this repo.
4. **Memory**: GART/GPUVM page tables, VRAM allocation, and CPU/GPU
   coherency rules.
5. **Command submission**: MES/kiq queues, ring buffers, fences, and
   interrupt completion. First milestone: a no-op packet that the GPU
   acknowledges.
6. **Graphics pipeline**: PM4 packet building, state setup, and a
   SPIR-V to RDNA 4 ISA shader compiler. This is the largest piece;
   Mesa's RADV + ACO is the reference implementation.
7. **Vulkan ICD**: instance/device enumeration, memory, command
   buffers, synchronization, and WSI presentation on top of the above.
8. **Steam**: only after Vulkan works, Steam additionally needs a
   Linux/Windows compatibility environment (syscalls, dynamic linker,
   32-bit libraries, DRM). That is a separate project from the driver.

## References

- Linux `amdgpu` driver (drivers/gpu/drm/amd) - register definitions,
  firmware loading order, PSP/SMU protocols.
- Mesa RADV/ACO (src/amd) - Vulkan implementation and shader compiler.
- AMD register headers in linux-firmware / amdgpu `*_offset.h` files.

## Next step

Run `gpu` on the RX 9070 machine and record the BAR layout and
subsystem IDs here. That confirms detection on real hardware before
any register is written.
