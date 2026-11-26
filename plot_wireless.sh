#!/bin/bash
# Generate all wireless static plots
python3 plot_experiment.py --type wireless --all
echo "Wireless plots saved to scratch/asran-output/"
