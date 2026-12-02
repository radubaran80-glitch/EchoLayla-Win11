# Evidence for the ASMedia ASM1083/1085 bridge

Recorded 2026-12-02. This is source evidence, not a diagnosis of the user's Windows system.

## Exact source

- Repository: https://github.com/torvalds/linux
- Commit: `0df89587a56e0f0392a9d5380334fb87ec4f2690`
- Path: `drivers/pci/quirks.c`
- Git blob SHA-1: `4a02fc80755da8888bfecbc7aded0c0804be95e9`
- Upstream file length: 242346 bytes
- Full source URL: https://github.com/torvalds/linux/blob/0df89587a56e0f0392a9d5380334fb87ec4f2690/drivers/pci/quirks.c
- Original file license header: `// SPDX-License-Identifier: GPL-2.0`

## ASPM workaround

Source lines 2538-2549:
https://github.com/torvalds/linux/blob/0df89587a56e0f0392a9d5380334fb87ec4f2690/drivers/pci/quirks.c#L2538

```c
static void quirk_disable_aspm_l0s_l1(struct pci_dev *dev)
{
	pcie_aspm_remove_cap(dev,
			     PCI_EXP_LNKCAP_ASPM_L0S | PCI_EXP_LNKCAP_ASPM_L1);
}

/*
 * ASM1083/1085 PCIe-PCI bridge devices cause AER timeout errors on the
 * upstream PCIe root port when ASPM is enabled. At least L0s mode is affected;
 * disable both L0s and L1 for now to be safe.
 */
DECLARE_PCI_FIXUP_HEADER(PCI_VENDOR_ID_ASMEDIA, 0x1080, quirk_disable_aspm_l0s_l1);
```

This upstream implementation removes both L0s and L1 capabilities for ASMedia device 0x1080. Its accompanying comment attributes upstream AER timeout errors to ASPM on ASM1083/1085.

## DMA alias workaround

Source lines 4558-4577:
https://github.com/torvalds/linux/blob/0df89587a56e0f0392a9d5380334fb87ec4f2690/drivers/pci/quirks.c#L4558

```c
/*
 * A few PCIe-to-PCI bridges fail to expose a PCIe capability, resulting in
 * using the wrong DMA alias for the device.  Some of these devices can be
 * used as either forward or reverse bridges, so we need to test whether the
 * device is operating in the correct mode.  We could probably apply this
 * quirk to PCI_ANY_ID, but for now we'll just use known offenders.  The test
 * is for a non-root, non-PCIe bridge where the upstream device is PCIe and
 * is not a PCIe-to-PCI bridge, then @pdev is actually a PCIe-to-PCI bridge.
 */
static void quirk_use_pcie_bridge_dma_alias(struct pci_dev *pdev)
{
	if (!pci_is_root_bus(pdev->bus) &&
	    pdev->hdr_type == PCI_HEADER_TYPE_BRIDGE &&
	    !pci_is_pcie(pdev) && pci_is_pcie(pdev->bus->self) &&
	    pci_pcie_type(pdev->bus->self) != PCI_EXP_TYPE_PCI_BRIDGE)
		pdev->dev_flags |= PCI_DEV_FLAG_PCIE_BRIDGE_ALIAS;
}
/* ASM1083/1085, https://bugzilla.kernel.org/show_bug.cgi?id=44881#c46 */
DECLARE_PCI_FIXUP_HEADER(PCI_VENDOR_ID_ASMEDIA, 0x1080,
			 quirk_use_pcie_bridge_dma_alias);
```

This workaround checks a specific reported bridge topology and marks the bridge to use a PCIe bridge DMA alias. The source associates ASMedia device 0x1080 with ASM1083/1085. This concerns the requester identity used for DMA translation, separate from the audio device's 32-bit descriptor address fields.

## Interpretation for this investigation

The parent investigation found historical Echo devices below PCI VEN_1B21 DEV_1080 REV_04; user photographs identify ASM1083 on a Delock 90062 adapter. The user reports that the Molex power input was connected, and that Echo 8.6 installs but produces distorted audio. The card is presently disconnected.

These Linux quirks make bridge power management, PCIe errors, and DMA remapping reasonable diagnostic branches. They do not prove that Windows lacks equivalent handling, that either quirk applies to the present Windows configuration, or that either explains the distortion. They also do not establish that an audio-driver rewrite would repair the bridge.

A meaningful hardware test needs the card connected and measurements of reproducible audio behavior, exact Windows version, active power policy, relevant PCIe/WHEA errors, and interrupt/DPC behavior. Any comparison of power settings must change one setting at a time and record the original value. No system settings were changed during source acquisition.

## Vendor cross-check

ASMedia's product page describes ASM1083 as an x1 PCIe to 32-bit PCI forward bridge, with a 33 MHz PCI bus, support for three PCI masters, and no PCIe ASPM support:
https://www.asmedia.com.tw/product/E8AyQ44sX3zPbruF/2f2yq89xz7URBZqD.html

The parent is separately verifying the Delock 90062 product documentation.

