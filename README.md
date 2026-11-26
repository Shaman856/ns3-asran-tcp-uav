# ASRAN TCP for UAV Networks in ns-3

Implementation and evaluation of **ASRAN** (Adaptive Ssthresh Reviser for flying Ad hoc Networks), a TCP congestion-control variant for UAV networks, in **ns-3.46.1**. The project also proposes **ASRAN-v2**, a route-change and delay-aware extension of ASRAN.

Done for **CSE 322: Computer Networks Sessional**, Department of CSE, BUET (April 2026). The full report is in [`report/Ns3_report.pdf`](report/Ns3_report.pdf).

**Base paper:** J. Y. Lee, W. Lee, H. Kim and H. Kim, "Adaptive TCP Transmission Adjustment for UAV Network Infrastructure," *Applied Sciences*, 2020.

## What is implemented

**TcpAsran** (`src/internet/model/tcp-asran.{h,cc}`): ASRAN as described in the paper, built on top of TCP NewReno.

- On a 3-duplicate-ACK loss: `ssthresh = max(cwnd / 2, last_max_cwnd)`, then `last_max_cwnd = cwnd`. After a short link disruption, the sender returns quickly to its previous sending rate instead of halving it.
- On a retransmission timeout: falls back to standard NewReno behaviour.

**TcpAsranV2** (`src/internet/model/tcp-asran-v2.{h,cc}`): my proposed extension, which classifies each loss before applying the ASRAN boost.

- **Sliding-window base RTT:** the minimum RTT over a recent time window, so the baseline follows UAV movement.
- **Route-change detection:** a sudden RTT step marks a route change. The next loss then uses the standard `cwnd / 2` and clears the `last_max_cwnd` memory.
- **Queuing-delay check:** if `RTT − RTT_base` is large relative to `RTT_base`, the loss is treated as real congestion and the boost is suppressed.
- Only losses classified as transient get the ASRAN boost, capped at `beta × cwnd`.

## Results

### UAV ad-hoc network (paper reproduction)

Six-node UAV topology from the paper (Figure 7), with a position-swap event and a transient link-outage model. 30 throughput samples per variant.

| Metric | TCP NewReno | ASRAN | ASRAN-v2 |
|---|---|---|---|
| Average throughput (Mbps) | 5.338 | 5.813 | 5.634 |
| Standard deviation (Mbps) | 2.111 | 2.472 | 2.517 |
| Gain over NewReno | — | +8.91% | +5.55% |

- ASRAN's +8.91% gain is close to the +13.4% reported in the paper.
- Jain's fairness index is 0.9988 (paper: 0.996).
- ASRAN-v2 gives up some of the gain in exchange for safety during route changes and real congestion.

### Wired and static wireless experiments

- **Wired (dumbbell, 10 Mbps bottleneck):** 45 runs varying number of nodes, number of flows and packet rate. ASRAN gains little throughput (about 10.5 vs 10.3 Mbps) but drops about 6× more packets than NewReno (3.7–4% vs 0.6%) and adds delay (47–48 vs 44 ms). ASRAN-v2 sits in between, with about 1% drops.
- **Wireless 802.11a (static, DSDV routing):** 60 runs, also varying the coverage area and measuring energy. All three variants reach nearly the same throughput. ASRAN shows slightly higher delay and drops, and ASRAN-v2 again sits in between.
- **Conclusion:** ASRAN helps where losses come from short link disruptions, as in UAV networks. Where losses come from real congestion, it makes things worse. ASRAN-v2's loss classification reduces that harm.

## Repository layout

The files mirror the ns-3.46.1 source tree, so they can be copied straight into an ns-3 checkout.

```
src/internet/model/
  tcp-asran.h, tcp-asran.cc          ASRAN congestion control
  tcp-asran-v2.h, tcp-asran-v2.cc    ASRAN-v2 congestion control
scratch/
  asran_simulation.cc                UAV ad-hoc scenario (paper reproduction)
  wired_simulation.cc                Wired dumbbell experiment
  wireless_static_simulation.cc      Static 802.11a ad-hoc experiment
run.sh                               UAV scenario for all variants + comparison plots
run_all_wired.sh                     Full wired parameter sweep + plots
run_all_wireless.sh                  Full wireless parameter sweep + plots
plot_comparison.py                   Throughput-over-time comparison (paper Figure 8)
plot_experiment.py                   Metric-vs-parameter plots for the sweeps
plot_wireless.sh                     Wireless plots only
report/Ns3_report.pdf                Project report
```

## How to run

1. Get **ns-3.46.1** and copy this repository's files into its root folder, keeping the same paths.
2. Register the new TCP variants in `src/internet/CMakeLists.txt`:
   - add `model/tcp-asran.cc` and `model/tcp-asran-v2.cc` to the source files list;
   - add `model/tcp-asran.h` and `model/tcp-asran-v2.h` to the header files list.
3. Configure and build:
   ```bash
   ./ns3 configure --enable-examples
   ./ns3 build
   ```
4. Run the experiments from the ns-3 root folder:
   ```bash
   bash run.sh               # UAV scenario: NewReno vs ASRAN vs ASRAN-v2
   bash run_all_wired.sh     # wired sweep (45 runs)
   bash run_all_wireless.sh  # wireless sweep (60 runs)
   ```
   Results (CSV files) and plots are written to `scratch/asran-output/`. Plotting needs Python 3 with matplotlib.

A single run can also be started directly, for example:

```bash
./ns3 run "asran_simulation --tcpVariant=TcpAsranV2 --swap1Enabled=true --outageEnabled=true"
```

`tcpVariant` accepts `TcpNewReno`, `TcpAsran` or `TcpAsranV2`.

## Author

Md Shadman Shafie, Department of CSE, BUET.
