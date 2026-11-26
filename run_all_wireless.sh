#!/bin/bash
rm -f scratch/asran-output/wireless-static-results.csv

echo "=== Wireless Static: vary nNodes ==="
for n in 20 40 60 80; do
  for tcp in TcpNewReno TcpAsran TcpAsranV2; do
    echo ">>> nNodes=$n, $tcp"
    ./ns3 run "wireless_static_simulation --tcpVariant=$tcp --nNodes=$n"
  done
done

echo "=== Wireless Static: vary nFlows ==="
for f in 10 20 30 40 50; do
  for tcp in TcpNewReno TcpAsran TcpAsranV2; do
    echo ">>> nFlows=$f, $tcp"
    ./ns3 run "wireless_static_simulation --tcpVariant=$tcp --nFlows=$f"
  done
done

echo "=== Wireless Static: vary packetsPerSec ==="
for p in 100 200 300 400 500; do
  for tcp in TcpNewReno TcpAsran TcpAsranV2; do
    echo ">>> packetsPerSec=$p, $tcp"
    ./ns3 run "wireless_static_simulation --tcpVariant=$tcp --packetsPerSec=$p"
  done
done

echo "=== Wireless Static: vary coverageMultiplier ==="
for c in 1 2 3 4 5; do
  for tcp in TcpNewReno TcpAsran TcpAsranV2; do
    echo ">>> coverageMultiplier=$c, $tcp"
    ./ns3 run "wireless_static_simulation --tcpVariant=$tcp --coverageMultiplier=$c"
  done
done

echo "=== Generating plots ==="
python3 plot_experiment.py --type wireless --all
echo "Done. All wireless results and plots in scratch/asran-output/"
