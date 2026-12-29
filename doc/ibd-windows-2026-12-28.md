# Mainnet initial sync on Windows, started on 2026-12-28

A new node on a Windows PC downloaded and verified the whole chain in **16h51m**: 46.2 million blocks. It started with an empty data directory on 2026-12-28 at 22:39:35 +09:00, and it had all blocks on 2026-12-29 at 15:30:43.

![Windows mainnet IBD graph: 16h51m29s and peak RSS 10.478 GiB](benchmarks/ibd-2026-12-28-windows-completed.png)

| Stage | End (+09:00) | Duration |
|---|---|---:|
| First header pass, 37.5 million headers | 04:38 | 5h59m |
| Second header pass, same headers | 06:37 | 1h59m |
| Remaining headers, first blocks | 09:06 | 2h29m |
| Remaining blocks | 15:31 | 6h25m |

## Conditions

This is one observed run, and it was used to develop the pull requests #34 to #42. Do not use it to compare versions:

- The node was stopped 12 times and continued with a newer program. The first two stages ran with #32 and #33. The other pull requests were added step by step after 06:47. The flat parts of the block height show these breaks.
- During the second header pass, nine of the ten peers were blocked by hand for 90 minutes, because the problem that #35 corrects made this pass slow.
- The same PC also built and tested software. From 10:40 to 11:47 and from 12:07 on, a second node was synchronizing.
- The node did not connect blocks from 15:25:53 to 15:30:03. #43 corrects this.

The PC has a Ryzen 9 5950X, 16 GB of RAM and an NVMe SSD, and runs Windows 11 Pro. The node ran with `-listen=0 -disablewallet=1` and default settings for all caches.

The Linux run in [the comparison of October 2026](ibd-mainnet-comparison-2026-10-16.md) took 17h29m for 44.9 million blocks. It used larger caches on another date, so the two times do not compare the systems.

The graph has one sample per minute. "Lazy PoW" shows the last background check of the stored headers, which starts after every restart.
