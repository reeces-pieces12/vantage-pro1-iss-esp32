# Captures

The recordings used to work out the protocol were made by **Nawor3565** and are attached to
[rtl_433 issue #3744](https://github.com/merbanan/rtl_433/issues/3744). They are not copied
here because they belong to someone else.

| File in the issue | Contents |
|---|---|
| `916.45M_2400k_samples.tar.gz` | Three raw IQ recordings, one packet each, 2.4 MHz sample rate |
| `vp1_916.45M_2400k_cont.ook.gz` | Pulse data for 24 packets, from 60 seconds |

**Watch out:** the `.ook` file says its sample rate is 250 kHz, but it was recorded at
2.4 MHz. Its times are 9.6 times too long, so 2000 us in the file is really 208 us.

The issue also has "bitbench" links, which hold about 150 more decoded packets with live wind
and a rain event.

A selection of decoded packets is listed in [`docs/protocol.md`](../docs/protocol.md#test-packets).
Recordings made with this project can go in this folder.
