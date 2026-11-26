#!/bin/bash
rm -f scratch/asran-output/wired-results.csv

echo "=== Wired: vary nNodes ==="
for n in 20 40 60 80 100; do
  for tcp in TcpNewReno TcpAsran TcpAsranV2; do
    echo ">>> nNodes=$n, $tcp"
    ./ns3 run "wired_simulation --tcpVariant=$tcp --nNodes=$n"
  done
done

echo "=== Wired: vary nFlows ==="
for f in 10 20 30 40 50; do
  for tcp in TcpNewReno TcpAsran TcpAsranV2; do
    echo ">>> nFlows=$f, $tcp"
    ./ns3 run "wired_simulation --tcpVariant=$tcp --nFlows=$f"
  done
done

echo "=== Wired: vary packetsPerSec ==="
for p in 100 200 300 400 500; do
  for tcp in TcpNewReno TcpAsran TcpAsranV2; do
    echo ">>> packetsPerSec=$p, $tcp"
    ./ns3 run "wired_simulation --tcpVariant=$tcp --packetsPerSec=$p"
  done
done

echo "=== Generating plots ==="
python3 plot_experiment.py --type wired --all
echo "Done. All wired results and plots in scratch/asran-output/"
