#!/bin/bash

./ns3 run "asran_simulation --tcpVariant=TcpNewReno --swap1Enabled=true --outageEnabled=true"
./ns3 run "asran_simulation --tcpVariant=TcpAsranV2 --swap1Enabled=true --outageEnabled=true"
./ns3 run "asran_simulation --tcpVariant=TcpAsran --swap1Enabled=true --outageEnabled=true"
python3 plot_comparison.py --outage on --swap single --variants TcpNewReno TcpAsran TcpAsranV2
python3 plot_comparison.py --outage on --swap single --variants TcpNewReno TcpAsranV2