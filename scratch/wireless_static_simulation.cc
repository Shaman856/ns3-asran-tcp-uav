/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * wireless_static_simulation.cc
 *
 * Wireless 802.11 (static) simulation for ASRAN evaluation.
 *
 * Topology:
 *   N nodes randomly placed in a square coverage area.
 *   WiFi 802.11a ad-hoc, DSDV routing, static positions.
 *
 * Parameters to vary:
 *   --nNodes:             20, 40, 60, 80, 100
 *   --nFlows:             10, 20, 30, 40, 50
 *   --packetsPerSec:      100, 200, 300, 400, 500
 *   --coverageMultiplier: 1, 2, 3, 4, 5  (area side = multiplier × txRange)
 *   --tcpVariant:         TcpNewReno, TcpAsran, TcpAsranV2
 *
 * Metrics:
 *   - Network throughput (Mbps)
 *   - Average end-to-end delay (ms)
 *   - Packet delivery ratio
 *   - Packet drop ratio
 *   - Energy consumption (J)
 *
 * Quick test:
 *   ./ns3 run "wireless_static_simulation"
 *   ./ns3 run "wireless_static_simulation --tcpVariant=TcpAsran"
 *   ./ns3 run "wireless_static_simulation --tcpVariant=TcpAsran --outageEnabled=true"
 *   ./ns3 run "wireless_static_simulation --nNodes=40 --coverageMultiplier=3"
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/wifi-module.h"
#include "ns3/mobility-module.h"
#include "ns3/dsdv-module.h"
#include "ns3/applications-module.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/energy-module.h"

#include <fstream>
#include <iomanip>
#include <cmath>
#include <sys/stat.h>

using namespace ns3;
using namespace ns3::energy;

NS_LOG_COMPONENT_DEFINE ("WirelessStaticSimulation");

// ================================================================
// Transient link outage model (TxPower toggling)
// ================================================================

static std::vector<Ptr<WifiPhy>> g_relayPhys;
static double g_normalTxPower  = 26.0;
static double g_outageStop     = 30.0;
static Ptr<UniformRandomVariable> g_outageRng;
static uint32_t g_outageCount  = 0;

void
LinkRestore (uint32_t relayIdx)
{
  if (relayIdx < g_relayPhys.size () && g_relayPhys[relayIdx])
    {
      g_relayPhys[relayIdx]->SetTxPowerStart (g_normalTxPower);
      g_relayPhys[relayIdx]->SetTxPowerEnd (g_normalTxPower);
    }
}

void
LinkOutage (Ptr<ExponentialRandomVariable> intervalRng, double outageDuration)
{
  double now = Simulator::Now ().GetSeconds ();
  if (now >= g_outageStop)
    return;

  uint32_t idx = g_outageRng->GetInteger (0, g_relayPhys.size () - 1);
  g_outageCount++;

  if (g_relayPhys[idx])
    {
      g_relayPhys[idx]->SetTxPowerStart (-100.0);
      g_relayPhys[idx]->SetTxPowerEnd (-100.0);
    }

  Simulator::Schedule (Seconds (outageDuration),
                       &LinkRestore, idx);

  double nextInterval = intervalRng->GetValue ();
  Simulator::Schedule (Seconds (outageDuration + nextInterval),
                       &LinkOutage, intervalRng, outageDuration);
}

// ================================================================

int
main (int argc, char* argv[])
{
  // ── Parameters ──

  std::string tcpVariant    = "TcpNewReno";
  uint32_t nNodes           = 20;
  uint32_t nFlows           = 10;
  uint32_t packetsPerSec    = 100;
  uint32_t packetSize       = 1024;
  uint32_t coverageMultiplier = 1;
  double   txRange          = 250.0;
  double   simDuration      = 30.0;

  // PHY parameters (same as ASRAN UAV simulation)
  double txPower            = 26.0;
  double rxSensitivity      = -80.0;
  double pathLossExponent   = 2.3;
  double refLoss            = 46.0;
  std::string dataRate      = "OfdmRate24Mbps";
  std::string ctrlRate      = "OfdmRate24Mbps";

  // Outage model
  bool   outageEnabled     = true;
  double outageInterval    = 1.0;
  double outageDuration    = 0.03;

  CommandLine cmd (__FILE__);
  cmd.AddValue ("tcpVariant",         "TcpNewReno, TcpAsran, or TcpAsranV2", tcpVariant);
  cmd.AddValue ("nNodes",             "Number of nodes (20-100)",             nNodes);
  cmd.AddValue ("nFlows",             "Number of TCP flows (10-50)",          nFlows);
  cmd.AddValue ("packetsPerSec",      "Packets per second per flow",         packetsPerSec);
  cmd.AddValue ("packetSize",         "Packet size in bytes",                 packetSize);
  cmd.AddValue ("coverageMultiplier", "Coverage area multiplier (1-5)",       coverageMultiplier);
  cmd.AddValue ("txRange",            "Transmission range (m)",               txRange);
  cmd.AddValue ("simDuration",        "Simulation duration (s)",              simDuration);
  cmd.AddValue ("txPower",            "Tx power (dBm)",                       txPower);
  cmd.AddValue ("pathLossExponent",   "Path loss exponent",                   pathLossExponent);
  cmd.AddValue ("outageEnabled",      "Enable transient link outage model",    outageEnabled);
  cmd.AddValue ("outageInterval",     "Mean time between outages (s)",         outageInterval);
  cmd.AddValue ("outageDuration",     "Duration of each outage (s)",           outageDuration);
  cmd.Parse (argc, argv);

  // ── Derived values ──

  double areaSide = coverageMultiplier * txRange;
  double appDataRate = packetsPerSec * packetSize * 8.0;
  std::string dataRateStr = std::to_string ((uint64_t)appDataRate) + "bps";

  if (nFlows > nNodes / 2)
    nFlows = nNodes / 2;

  double appStart = 5.0;
  double appStop  = simDuration;
  double simStop  = simDuration + 1.0;

  double initialEnergy = 100.0;  // Joules per node

  // ── Output directory ──

  std::string outputDir = "scratch/asran-output";
  mkdir (outputDir.c_str (), 0755);

  // ── TCP variant ──

  Config::SetDefault ("ns3::TcpL4Protocol::SocketType",
                      TypeIdValue (TypeId::LookupByName ("ns3::" + tcpVariant)));
  Config::SetDefault ("ns3::TcpSocket::SegmentSize",
                      UintegerValue (packetSize));

  // ── Create nodes ──

  NodeContainer nodes;
  nodes.Create (nNodes);

  // ── Mobility: random static placement in square area ──

  MobilityHelper mobility;
  mobility.SetPositionAllocator (
      "ns3::RandomRectanglePositionAllocator",
      "X", StringValue ("ns3::UniformRandomVariable[Min=0|Max=" +
                         std::to_string (areaSide) + "]"),
      "Y", StringValue ("ns3::UniformRandomVariable[Min=0|Max=" +
                         std::to_string (areaSide) + "]"));
  mobility.SetMobilityModel ("ns3::ConstantPositionMobilityModel");
  mobility.Install (nodes);

  // ── WiFi ad-hoc ──

  WifiHelper wifi;
  wifi.SetStandard (WIFI_STANDARD_80211a);
  wifi.SetRemoteStationManager ("ns3::ConstantRateWifiManager",
                                "DataMode",    StringValue (dataRate),
                                "ControlMode", StringValue (ctrlRate));

  WifiMacHelper mac;
  mac.SetType ("ns3::AdhocWifiMac");

  YansWifiChannelHelper channel;
  channel.AddPropagationLoss ("ns3::LogDistancePropagationLossModel",
                              "Exponent",         DoubleValue (pathLossExponent),
                              "ReferenceLoss",    DoubleValue (refLoss),
                              "ReferenceDistance", DoubleValue (1.0));
  channel.SetPropagationDelay ("ns3::ConstantSpeedPropagationDelayModel");

  YansWifiPhyHelper phy;
  phy.SetChannel (channel.Create ());
  phy.Set ("TxPowerStart",  DoubleValue (txPower));
  phy.Set ("TxPowerEnd",    DoubleValue (txPower));
  phy.Set ("RxSensitivity", DoubleValue (rxSensitivity));

  NetDeviceContainer devices = wifi.Install (phy, mac, nodes);

  // ── Outage model setup (if enabled) ──

  if (outageEnabled)
    {
      g_normalTxPower = txPower;
      g_outageStop    = appStop;

      for (uint32_t i = 0; i < nNodes; ++i)
        {
          Ptr<WifiNetDevice> wdev =
              DynamicCast<WifiNetDevice> (devices.Get (i));
          if (wdev)
            g_relayPhys.push_back (wdev->GetPhy ());
          else
            g_relayPhys.push_back (nullptr);
        }

      g_outageRng = CreateObject<UniformRandomVariable> ();
      g_outageRng->SetAttribute ("Min", DoubleValue (0));
      g_outageRng->SetAttribute ("Max", DoubleValue (g_relayPhys.size () - 1));
      g_outageRng->SetStream (100);

      Ptr<ExponentialRandomVariable> intervalRng =
          CreateObject<ExponentialRandomVariable> ();
      intervalRng->SetAttribute ("Mean", DoubleValue (outageInterval));
      intervalRng->SetStream (101);

      Simulator::Schedule (Seconds (appStart + 0.5),
                           &LinkOutage, intervalRng, outageDuration);
    }

  // ── Energy model ──

  BasicEnergySourceHelper energyHelper;
  energyHelper.Set ("BasicEnergySourceInitialEnergyJ", DoubleValue (initialEnergy));
  EnergySourceContainer energySources = energyHelper.Install (nodes);

  WifiRadioEnergyModelHelper radioEnergyHelper;
  DeviceEnergyModelContainer deviceModels =
      radioEnergyHelper.Install (devices, energySources);

  // ── DSDV routing + Internet stack ──

  DsdvHelper dsdv;
  dsdv.Set ("PeriodicUpdateInterval", TimeValue (Seconds (3.0)));
  dsdv.Set ("SettlingTime", TimeValue (Seconds (2.0)));

  InternetStackHelper internet;
  internet.SetRoutingHelper (dsdv);
  internet.Install (nodes);

  // ── IP addressing ──

  Ipv4AddressHelper ipv4;
  ipv4.SetBase ("10.1.1.0", "255.255.255.0");
  Ipv4InterfaceContainer interfaces = ipv4.Assign (devices);

  // ── Applications: nFlows TCP flows (src[i] → dst[i]) ──
  //   Sources: nodes 0 .. nFlows-1
  //   Destinations: nodes nFlows .. 2*nFlows-1

  uint16_t basePort = 9;

  for (uint32_t f = 0; f < nFlows; ++f)
    {
      uint32_t srcIdx = f;
      uint32_t dstIdx = nFlows + f;
      uint16_t port   = basePort + f;

      Ipv4Address dstAddr = interfaces.GetAddress (dstIdx);

      // Sink
      PacketSinkHelper sinkHelper ("ns3::TcpSocketFactory",
          InetSocketAddress (Ipv4Address::GetAny (), port));
      ApplicationContainer sinkApp = sinkHelper.Install (nodes.Get (dstIdx));
      sinkApp.Start (Seconds (0.0));
      sinkApp.Stop (Seconds (simStop));

      // OnOff sender
      OnOffHelper senderHelper ("ns3::TcpSocketFactory",
          InetSocketAddress (dstAddr, port));
      senderHelper.SetAttribute ("DataRate", StringValue (dataRateStr));
      senderHelper.SetAttribute ("PacketSize", UintegerValue (packetSize));
      senderHelper.SetAttribute ("OnTime",
          StringValue ("ns3::ConstantRandomVariable[Constant=1]"));
      senderHelper.SetAttribute ("OffTime",
          StringValue ("ns3::ConstantRandomVariable[Constant=0]"));

      ApplicationContainer senderApp = senderHelper.Install (nodes.Get (srcIdx));
      senderApp.Start (Seconds (appStart + f * 0.05));
      senderApp.Stop (Seconds (appStop));
    }

  // ── Flow Monitor ──

  FlowMonitorHelper flowMonHelper;
  Ptr<FlowMonitor> flowMon = flowMonHelper.InstallAll ();

  // ── Print configuration ──

  std::cout << "\n=== Wireless Static Simulation ===\n"
            << "  TCP variant     : " << tcpVariant << "\n"
            << "  Nodes           : " << nNodes << "\n"
            << "  Flows           : " << nFlows << "\n"
            << "  Packets/sec     : " << packetsPerSec << " (" << dataRateStr << " per flow)\n"
            << "  Packet size     : " << packetSize << " B\n"
            << "  Coverage area   : " << areaSide << " x " << areaSide << " m ("
            << coverageMultiplier << " x Tx_range)\n"
            << "  Tx range        : " << txRange << " m\n"
            << "  WiFi            : 802.11a, " << dataRate << ", TxPower=" << txPower << " dBm\n"
            << "  Propagation     : LogDistance (n=" << pathLossExponent
            << ", ref=" << refLoss << " dB)\n"
            << "  Routing         : DSDV\n"
            << "  Outage model    : "
            << (outageEnabled ? "ENABLED" : "DISABLED") << "\n";
  if (outageEnabled)
    {
      std::cout << "  Outage int      : " << outageInterval << " s (mean)\n"
                << "  Outage dur      : " << (outageDuration * 1000) << " ms\n";
    }
  std::cout << "  Sim duration    : " << simDuration << " s\n"
            << "==================================\n\n";

  // ── Run ──

  Simulator::Stop (Seconds (simStop));
  Simulator::Run ();

  // ── Collect metrics from FlowMonitor ──

  flowMon->CheckForLostPackets ();
  Ptr<Ipv4FlowClassifier> classifier =
      DynamicCast<Ipv4FlowClassifier> (flowMonHelper.GetClassifier ());
  FlowMonitor::FlowStatsContainer stats = flowMon->GetFlowStats ();

  double totalThroughput = 0.0;
  double totalDelay      = 0.0;
  uint64_t totalTxPackets = 0;
  uint64_t totalRxPackets = 0;
  uint64_t totalLostPackets = 0;
  uint32_t flowCount     = 0;

  for (auto& entry : stats)
    {
      FlowMonitor::FlowStats fs = entry.second;

      if (fs.rxPackets > 0)
        {
          double duration = (fs.timeLastRxPacket - fs.timeFirstTxPacket).GetSeconds ();
          if (duration > 0)
            totalThroughput += (fs.rxBytes * 8.0) / (duration * 1e6);

          totalDelay += fs.delaySum.GetMilliSeconds ();
        }

      totalTxPackets += fs.txPackets;
      totalRxPackets += fs.rxPackets;
      totalLostPackets += fs.lostPackets;
      flowCount++;
    }

  double avgDelay = (totalRxPackets > 0)
                    ? (totalDelay / totalRxPackets)
                    : 0.0;
  double pdr = (totalTxPackets > 0)
               ? ((double)totalRxPackets / totalTxPackets)
               : 0.0;
  double dropRatio = (totalTxPackets > 0)
                     ? ((double)totalLostPackets / totalTxPackets)
                     : 0.0;

  // ── Collect energy consumption ──

  double totalEnergyConsumed = 0.0;
  for (uint32_t i = 0; i < energySources.GetN (); ++i)
    {
      double remaining = energySources.Get (i)->GetRemainingEnergy ();
      totalEnergyConsumed += (initialEnergy - remaining);
    }

  // ── Print results ──

  std::cout << "\n=== Results: " << tcpVariant << " ===\n"
            << "  Throughput      : " << totalThroughput << " Mbps\n"
            << "  Avg delay       : " << avgDelay << " ms\n"
            << "  Delivery ratio  : " << pdr << "\n"
            << "  Drop ratio      : " << dropRatio << "\n"
            << "  Energy consumed : " << totalEnergyConsumed << " J\n"
            << "  Tx packets      : " << totalTxPackets << "\n"
            << "  Rx packets      : " << totalRxPackets << "\n"
            << "  Lost packets    : " << totalLostPackets << "\n"
            << "  Flows monitored : " << flowCount << "\n"
            << "  Link outages    : " << g_outageCount << "\n"
            << "==================================\n";

  // ── Save summary CSV (append mode) ──

  std::string summaryFile = outputDir + "/wireless-static-results.csv";

  bool fileExists = false;
  {
    std::ifstream check (summaryFile.c_str ());
    fileExists = check.good ();
  }

  std::ofstream csv (summaryFile.c_str (), std::ios::app);
  if (!fileExists)
    {
      csv << "tcp_variant,nNodes,nFlows,packetsPerSec,coverageMultiplier,"
          << "throughput_mbps,avg_delay_ms,delivery_ratio,drop_ratio,energy_joules\n";
    }
  csv << tcpVariant << ","
      << nNodes << ","
      << nFlows << ","
      << packetsPerSec << ","
      << coverageMultiplier << ","
      << totalThroughput << ","
      << avgDelay << ","
      << pdr << ","
      << dropRatio << ","
      << totalEnergyConsumed << "\n";
  csv.close ();

  std::cout << "  Results appended to: " << summaryFile << "\n\n";

  Simulator::Destroy ();
  return 0;
}