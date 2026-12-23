# Captures

Recordings of a working original Vantage Pro ISS, made by **Nawor3565** and posted in
[rtl_433 issue #3744](https://github.com/merbanan/rtl_433/issues/3744). They are included here
with permission, and they are still Nawor3565's work.

| File in [`nawor3565`](nawor3565) | Contents |
|---|---|
| `916.45M_2400k_samples.tar.gz` | Three raw IQ recordings, one packet each, 2.4 MHz sample rate |
| `vp1_916.45M_2400k_cont.ook.gz` | Pulse data for 24 packets, from 60 seconds |
| `bitbench_5_humidity_hair_dryer.txt` | 31 humidity packets while a hair dryer was used on the sensor |
| `bitbench_6_rain_rate_event.txt` | 140 rain rate packets with live wind, before, during and after bucket tips |
| `bitbench_7_overnight_no_sensors.txt` | 22 packets with no external sensors plugged in |
| `bitbench_5_to_7_decoded.csv` | The three lists above, decoded, with the CRC checked |

**Watch out:** the `.ook` file says its sample rate is 250 kHz, but it was recorded at
2.4 MHz. Its times are 9.6 times too long, so 2000 us in the file is really 208 us.

The numbers 5 to 7 are the order of the "bitbench" links in the issue. Links 1 to 4 were posted
by ProfBoc75 and are not copied here. They hold packets from the same ISS.

A selection of decoded packets is listed in [`docs/protocol.md`](../docs/protocol.md#test-packets).
