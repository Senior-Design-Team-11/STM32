# Scanner and tag firmware

| Folder | Scanner | Tag |
|---|---|---|
| [01-original](01-original) | Full program-flash readback of the original scanner | Full program-flash readback of the original bench tag |
| [02-earlier-demo](02-earlier-demo) | Earlier Search/Edit and developer interface | Four named pulse-width ID builds |
| [03-dma-dev](03-dma-dev) | Continuous DMA acquisition, ID, LOCATE and the developer measurement screens | Four named Manchester ID builds |

The scanner binaries target STM32F746. Tag binaries target STM32U031. The four named IDs are Kathleen 2026, Allan 6769, Ava 420 and Max 1111. Each folder contains SHA-256 hashes. Original board identifiers and restoration metadata are in [bench/originals](../bench/originals). The earlier demo source is scanner c81553a and tag 336408c. Symbols for the current build are in [bench/streaming-images](../bench/streaming-images). [Developer controls and bench verification](../bench/STREAMING.md)
