# Verified printer mechanics

The installed PPD resources were read from `/Library/Printers/PPDs/Contents/Resources`.  They define separate print and fax profiles for both `C1765nf` and `C1765nfw`. The print PPDs select the x86_64 CUPS raster filter `dlthm1z` (SHA-256 `135d4b7e4124dd62048a9013153f18c75d614696236818438e8214d6b082f2b3`); the fax PPDs select the distinct x86_64 filter `dltfm1z`. The values below are observed from those installed PPDs and the print filter, not connection guesses.

| Rule/value | Observed behavior | Evidence / original address |
| --- | --- | --- |
| Default paper | `A4`, 595 × 842 PostScript points | PPD `DefaultPageSize: A4` |
| Default quality | `600dpi`; raster header resolution is emitted as `RESOLUTION` | PPD `DefaultDrvResolution: 600dpi`; `_Setup` `0x100004a00`, `0x1000050a5` |
| Default color | `RGB`; grayscale when raster color-space field at `+0x184` equals `8` | PPD `DefaultColorModel: RGB`; `_Setup` `0x100004a00` |
| Color protocol | color emits `@PJL SET RENDERMODE=COLOR`; grayscale emits `@PJL SET RENDERMODE=GRAYSCALE` | `_Setup` `0x100004a00` |
| Bits per pixel | `2` normally; `1` when `_IsSWIFT != 0` | `_Setup` `0x100004a00` |
| Duplex protocol | emits `@PJL SET DUPLEX=<choice>`; manual duplex also emits `IWASIDE2START`, `IWAMANUALDUP`, and `PAGES` | `_Setup` `0x100004a00`; xrefs `0x100004d98`, `0x1000055ec` |
| Manual-duplex side 2 | if `header[0x108] == 1`, `floor(Page × copies / 2) + 1`; otherwise `floor(Page / 2) + 1` | `_Setup` `0x100004a00` |
| Copies | from raster header `+0x154`; emitted as `@PJL SET COPIES=<n>` | `_Setup` `0x100004a00`, xref `0x1000051d9` |
| Media source | emits `@PJL SET MEDIASOURCE=0` | `_Setup` `0x100004a00` |
| Duplex constraints | invalid with Label, Envelope, and side-2 media types | C1765nfw PPD `UIConstraints` |
| Invalid paper | exits with `ERROR: Invalid <PageSize> option.` when neither `PageSize` nor `Media` resolves | `_main` `0x1000058d0`, branch around `0x10000ae74` |
| PPD conflict repair | calls CUPS conflict resolution and aborts when it cannot repair conflicts | `_main` `0x1000058d0`; messages `0x100012668`, `0x1000126a8`, `0x1000126d8` |

## Fax profile evidence

Both installed fax PPDs (`Dell C1765nf Color MFP Fax` and `Dell C1765nfw Color MFP Fax`) use `dltfm1z`, default to A4 with a `203x98dpi` monochrome fax mode, and offer `203x98`, `203x196`, `203x392`, and `406x392` dpi. They have a different capability surface from the color print PPDs: four paper sizes (A4, Letter, Folio, Legal), image rotation, black-density controls, collating, and skip-blank-pages.

The original dynamically loads `/Library/Printers/Dell/lib/dlthm1zcl.dylib` for color adjustment. This Apple Silicon port deliberately does not load that legacy Intel library. `_InitDllInterface` at `0x1000040f0` terminates if it cannot open it.

The native decompilation came from Craft Anything's clean-room lifter; register-level types and reconstructed conditions retain that tool's stated uncertainty.

## MFD capability scope

The package preserves all four source PPDs in `/Library/Application Support/Dell C1765/PPDs` so their printer/fax definitions travel with the installer without overwriting a system PPD. The app reconstructs the observed print job setup; it does not yet provide arm64 CUPS implementations of either legacy `dlthm1z` or `dltfm1z` filter, and does not load the legacy Intel ICA binary at `/Library/Image Capture/Devices/Dell C1765 MFP Scanner (ICA).app`.
