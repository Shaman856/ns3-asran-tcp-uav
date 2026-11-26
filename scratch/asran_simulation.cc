/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * asran_simulation.cc
 *
 * Reproduction of Section 5.2 from:
 *   "Adaptive TCP Transmission Adjustment for UAV Network Infrastructure"
 *   Lee et al., Appl. Sci. 2020, 10, 1161
 *
 * Topology (paper Figure 7):
 *   Operating_UAV(0) -> UAV1(1) -> UAV2(2) -> GCS(5)
 *   UAV3(3) and UAV4(4) are alternate relays.
 *   During simulation, UAV2 and UAV3 exchange positions,
 *   forcing DSDV to reconverge and causing transient disruption.
 *
 * Usage:
 *   ./ns3 run "asran_simulation --tcpVariant=TcpNewReno"
 *   ./ns3 run "asran_simulation --tcpVariant=TcpAsran"
 *   ./ns3 run "asran_simulation --tcpVariant=TcpAsranV2"
 *   ./ns3 run "asran_simulation --tcpVariant=TcpAsran --swap1Enabled=false --outageEnabled=true"
 *   ./ns3 run "asran_simulation --tcpVariant=TcpAsran --outageEnabled=true"
 *   ./ns3 run "asran_simulation --tcpVariant=TcpAsran --swap2Enabled=true"
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/wifi-module.h"
#include "ns3/mobility-module.h"
#include "ns3/dsdv-module.h"
#include "ns3/applications-module.h"

#include <fstream>
#include <iomanip>
#include <vector>
#include <cmath>
#include <sys/stat.h>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("AsranSimulation");

// ================================================================
// Measurement state
// ================================================================

static uint64_t      g_totalRxBytes = 0;
static uint64_t      g_lastRxBytes  = 0;
static std::ofstream g_csvFile;
static std::vector<double> g_samples;

// ================================================================
// Transient link outage model (TxPower toggling)
// ================================================================

static std::vector<Ptr<WifiPhy>> g_relayPhys;
static double g_normalTxPower  = 26.0;
static double g_outageInterval = 1.0;
static double g_outageDuration = 0.03;
static double g_outageStop     = 35.0;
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
LinkOutage (Ptr<ExponentialRandomVariable> intervalRng)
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

  Simulator::Schedule (Seconds (g_outageDuration),
                       &LinkRestore, idx);

  double nextInterval = intervalRng->GetValue ();
  Simulator::Schedule (Seconds (g_outageDuration + nextInterval),
                       &LinkOutage, intervalRng);
}

// ----------------------------------------------------------------
// PacketSink "Rx" callback
// ----------------------------------------------------------------

void
SinkRxCallback (Ptr<const Packet> packet, const Address& address)
{
  g_totalRxBytes += packet->GetSize ();
}

// ----------------------------------------------------------------
// Periodic throughput sampler (every 1 second)
// ----------------------------------------------------------------

void
ThroughputSampler (double intervalSec)
{
  double now = Simulator::Now ().GetSeconds ();

  uint64_t deltaBytes = g_totalRxBytes - g_lastRxBytes;
  double throughputMbps = (deltaBytes * 8.0) / (intervalSec * 1e6);
  g_lastRxBytes = g_totalRxBytes;

  g_samples.push_back (throughputMbps);

  g_csvFile << std::fixed << std::setprecision (3)
            << now << "," << throughputMbps << "\n";

  Simulator::Schedule (Seconds (intervalSec),
                       &ThroughputSampler, intervalSec);
}

// ================================================================
// Main
// ================================================================

int
main (int argc, char* argv[])
{
  // ── Command-line parameters ──

  std::string tcpVariant = "TcpNewReno";
  double appStart        = 5.0;
  double appStop         = 35.0;
  bool   swap1Enabled    = true;
  double swapStart       = 15.0;
  double swapEnd         = 17.0;
  bool   swap2Enabled    = false;
  double swap2Start      = 25.0;
  double swap2End        = 27.0;
  bool   outageEnabled   = false;
  double outageInterval  = 1.0;
  double outageDuration  = 0.03;
  double dsdvUpdateInterval = 3.0;
  double dsdvSettlingTime   = 2.0;

  // PHY & propagation — UAV open-air environment
  double txPower           = 26.0;
  double rxSensitivity     = -80.0;
  double pathLossExponent  = 2.3;
  double refLoss           = 46.0;
  std::string dataRate     = "OfdmRate24Mbps";
  std::string ctrlRate     = "OfdmRate24Mbps";

  // TCP tuning
  uint32_t tcpBufSize      = 2097152;   // 2 MB
  uint32_t initCwnd        = 4;

  CommandLine cmd (__FILE__);
  cmd.AddValue ("tcpVariant",     "TcpNewReno, TcpAsran, or TcpAsranV2",  tcpVariant);
  cmd.AddValue ("appStart",       "Application start time (s)",            appStart);
  cmd.AddValue ("appStop",        "Application stop time (s)",             appStop);
  cmd.AddValue ("swap1Enabled",   "Enable first UAV swap",                 swap1Enabled);
  cmd.AddValue ("swapStart",      "UAV swap 1 start time (s)",             swapStart);
  cmd.AddValue ("swapEnd",        "UAV swap 1 end time (s)",               swapEnd);
  cmd.AddValue ("swap2Enabled",   "Enable second UAV swap",                swap2Enabled);
  cmd.AddValue ("swap2Start",     "UAV swap 2 start time (s)",             swap2Start);
  cmd.AddValue ("swap2End",       "UAV swap 2 end time (s)",               swap2End);
  cmd.AddValue ("outageEnabled",  "Enable transient link outage model",    outageEnabled);
  cmd.AddValue ("outageInterval", "Mean time between outages (s)",         outageInterval);
  cmd.AddValue ("outageDuration", "Duration of each outage (s)",           outageDuration);
  cmd.AddValue ("dsdvUpdateInterval", "DSDV PeriodicUpdateInterval (s)",  dsdvUpdateInterval);
  cmd.AddValue ("dsdvSettlingTime",   "DSDV SettlingTime (s)",             dsdvSettlingTime);
  cmd.AddValue ("txPower",           "Tx power (dBm)",                    txPower);
  cmd.AddValue ("rxSensitivity",     "Rx sensitivity (dBm)",              rxSensitivity);
  cmd.AddValue ("pathLossExponent",  "Path loss exponent",                pathLossExponent);
  cmd.AddValue ("refLoss",           "Reference loss at 1m (dB)",         refLoss);
  cmd.AddValue ("dataRate",          "WiFi PHY data rate",                dataRate);
  cmd.AddValue ("ctrlRate",          "WiFi PHY control rate",             ctrlRate);
  cmd.AddValue ("tcpBufSize",        "TCP send/recv buffer size (bytes)", tcpBufSize);
  cmd.AddValue ("initCwnd",          "TCP initial CWND (segments)",       initCwnd);
  cmd.Parse (argc, argv);

  // ── Derived ──

  double simStop = appStop + 1.0;

  // ── Output directory ──

  std::string outputDir = "scratch/asran-output";
  mkdir (outputDir.c_str (), 0755);

  // ── TCP variant selection ──

  Config::SetDefault ("ns3::TcpL4Protocol::SocketType",
                      TypeIdValue (TypeId::LookupByName ("ns3::" + tcpVariant)));

  // ── TCP socket tuning ──

  uint32_t segmentSize = 1448;
  Config::SetDefault ("ns3::TcpSocket::SegmentSize",
                      UintegerValue (segmentSize));
  Config::SetDefault ("ns3::TcpSocket::SndBufSize",
                      UintegerValue (tcpBufSize));
  Config::SetDefault ("ns3::TcpSocket::RcvBufSize",
                      UintegerValue (tcpBufSize));
  Config::SetDefault ("ns3::TcpSocket::InitialCwnd",
                      UintegerValue (initCwnd));

  // ── Node creation (6 nodes, paper Figure 7) ──

  NodeContainer nodes;
  nodes.Create (6);

  // ── Positions (150m hops, UAV open-air environment) ──

  Vector posOpUav (   0.0,   0.0, 50.0);
  Vector posUav1  (   0.0, 150.0, 50.0);
  Vector posUav2  (   0.0, 300.0, 50.0);
  Vector posUav3  (-200.0, 300.0, 50.0);
  Vector posUav4  ( 100.0, 300.0, 50.0);
  Vector posGcs   (   0.0, 450.0,  0.0);

  // ── Mobility ──

  Ptr<ConstantPositionMobilityModel> mob0 = CreateObject<ConstantPositionMobilityModel> ();
  mob0->SetPosition (posOpUav);
  nodes.Get (0)->AggregateObject (mob0);

  Ptr<ConstantPositionMobilityModel> mob1 = CreateObject<ConstantPositionMobilityModel> ();
  mob1->SetPosition (posUav1);
  nodes.Get (1)->AggregateObject (mob1);

  Ptr<ConstantPositionMobilityModel> mob4 = CreateObject<ConstantPositionMobilityModel> ();
  mob4->SetPosition (posUav4);
  nodes.Get (4)->AggregateObject (mob4);

  Ptr<ConstantPositionMobilityModel> mob5 = CreateObject<ConstantPositionMobilityModel> ();
  mob5->SetPosition (posGcs);
  nodes.Get (5)->AggregateObject (mob5);

  if (swap1Enabled)
    {
      Ptr<WaypointMobilityModel> mobUav2 = CreateObject<WaypointMobilityModel> ();
      mobUav2->AddWaypoint (Waypoint (Seconds (0.0),       posUav2));
      mobUav2->AddWaypoint (Waypoint (Seconds (swapStart), posUav2));
      mobUav2->AddWaypoint (Waypoint (Seconds (swapEnd),   posUav3));
      if (swap2Enabled)
        {
          mobUav2->AddWaypoint (Waypoint (Seconds (swap2Start), posUav3));
          mobUav2->AddWaypoint (Waypoint (Seconds (swap2End),   posUav2));
        }
      nodes.Get (2)->AggregateObject (mobUav2);

      Ptr<WaypointMobilityModel> mobUav3 = CreateObject<WaypointMobilityModel> ();
      mobUav3->AddWaypoint (Waypoint (Seconds (0.0),       posUav3));
      mobUav3->AddWaypoint (Waypoint (Seconds (swapStart), posUav3));
      mobUav3->AddWaypoint (Waypoint (Seconds (swapEnd),   posUav2));
      if (swap2Enabled)
        {
          mobUav3->AddWaypoint (Waypoint (Seconds (swap2Start), posUav2));
          mobUav3->AddWaypoint (Waypoint (Seconds (swap2End),   posUav3));
        }
      nodes.Get (3)->AggregateObject (mobUav3);
    }
  else
    {
      Ptr<ConstantPositionMobilityModel> mob2 = CreateObject<ConstantPositionMobilityModel> ();
      mob2->SetPosition (posUav2);
      nodes.Get (2)->AggregateObject (mob2);

      Ptr<ConstantPositionMobilityModel> mob3 = CreateObject<ConstantPositionMobilityModel> ();
      mob3->SetPosition (posUav3);
      nodes.Get (3)->AggregateObject (mob3);
    }

  // ── WiFi ad-hoc (802.11a, fixed rate, explicit propagation) ──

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
      g_normalTxPower  = txPower;
      g_outageInterval = outageInterval;
      g_outageDuration = outageDuration;
      g_outageStop     = appStop;

      for (uint32_t i = 1; i <= 4; ++i)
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
                           &LinkOutage, intervalRng);
    }

  // ── DSDV routing + Internet stack ──

  DsdvHelper dsdv;
  dsdv.Set ("PeriodicUpdateInterval", TimeValue (Seconds (dsdvUpdateInterval)));
  dsdv.Set ("SettlingTime", TimeValue (Seconds (dsdvSettlingTime)));
  InternetStackHelper internet;
  internet.SetRoutingHelper (dsdv);
  internet.Install (nodes);

  // ── IP addressing ──

  Ipv4AddressHelper ipv4;
  ipv4.SetBase ("10.1.1.0", "255.255.255.0");
  Ipv4InterfaceContainer interfaces = ipv4.Assign (devices);

  Ipv4Address gcsAddr = interfaces.GetAddress (5);

  // ── TCP applications ──

  uint16_t sinkPort = 9;

  PacketSinkHelper sinkHelper ("ns3::TcpSocketFactory",
      InetSocketAddress (Ipv4Address::GetAny (), sinkPort));
  ApplicationContainer sinkApp = sinkHelper.Install (nodes.Get (5));
  sinkApp.Start (Seconds (0.0));
  sinkApp.Stop  (Seconds (simStop));

  sinkApp.Get (0)->TraceConnectWithoutContext ("Rx",
      MakeCallback (&SinkRxCallback));

  BulkSendHelper senderHelper ("ns3::TcpSocketFactory",
      InetSocketAddress (gcsAddr, sinkPort));
  senderHelper.SetAttribute ("MaxBytes",  UintegerValue (0));
  senderHelper.SetAttribute ("SendSize",  UintegerValue (segmentSize));

  ApplicationContainer senderApp = senderHelper.Install (nodes.Get (0));
  senderApp.Start (Seconds (appStart));
  senderApp.Stop  (Seconds (appStop));

  // ── Per-second throughput CSV ──

  std::string swapTag;
  if (!swap1Enabled)
    swapTag = "no-swap";
  else if (swap2Enabled)
    swapTag = "double-swap";
  else
    swapTag = "single-swap";
  std::string outageTag = outageEnabled ? "outage-on" : "outage-off";
  std::string fileSuffix = tcpVariant + "-" + outageTag + "-" + swapTag;

  std::string csvFilename = outputDir + "/throughput-" + fileSuffix + ".csv";
  g_csvFile.open (csvFilename.c_str ());
  g_csvFile << "time_s,throughput_mbps\n";

  Simulator::Schedule (Seconds (appStart + 1.0),
                       &ThroughputSampler, 1.0);

  // ── Print configuration ──

  std::cout << "\n=== ASRAN Simulation ===\n"
            << "  TCP variant : " << tcpVariant << "\n"
            << "  App window  : [" << appStart << ", " << appStop << "] s\n"
            << "  Swap 1      : "
            << (swap1Enabled
                ? "[" + std::to_string ((int)swapStart) + ", "
                      + std::to_string ((int)swapEnd) + "] s"
                : "DISABLED")
            << "\n"
            << "  Swap 2      : "
            << (swap2Enabled
                ? "[" + std::to_string ((int)swap2Start) + ", "
                      + std::to_string ((int)swap2End) + "] s"
                : "DISABLED")
            << "\n"
            << "  Outage model: "
            << (outageEnabled ? "ENABLED" : "DISABLED") << "\n";
  if (outageEnabled)
    {
      std::cout << "  Outage int  : " << outageInterval << " s (mean)\n"
                << "  Outage dur  : " << (outageDuration * 1000) << " ms\n";
    }
  std::cout << "  Sim stop    : " << simStop << " s\n"
            << "  WiFi        : 802.11a, " << dataRate << ", TxPower=" << txPower << " dBm\n"
            << "  Propagation : LogDistance (n=" << pathLossExponent
            << ", ref=" << refLoss << " dB)\n"
            << "  TCP buffers : " << tcpBufSize << " B, initCwnd=" << initCwnd << "\n"
            << "  Routing     : DSDV (update=" << dsdvUpdateInterval
            << "s, settling=" << dsdvSettlingTime << "s)\n"
            << "  Output CSV  : " << csvFilename << "\n"
            << "========================\n\n";

  // ── Run ──

  Simulator::Stop (Seconds (simStop));
  Simulator::Run ();

  // ── Post-processing ──

  g_csvFile.close ();

  Ptr<PacketSink> sink = DynamicCast<PacketSink> (sinkApp.Get (0));
  uint64_t totalRxBytes = sink->GetTotalRx ();
  double duration = appStop - appStart;
  double avgThroughput = (totalRxBytes * 8.0) / (duration * 1e6);

  double meanThroughput = 0.0;
  if (!g_samples.empty ())
    {
      for (double x : g_samples) meanThroughput += x;
      meanThroughput /= g_samples.size ();
    }

  double stdDev = 0.0;
  if (g_samples.size () > 1)
    {
      double sumSq = 0.0;
      for (double x : g_samples)
        sumSq += (x - meanThroughput) * (x - meanThroughput);
      stdDev = std::sqrt (sumSq / (g_samples.size () - 1));
    }

  uint32_t zeroSeconds = 0;
  for (double x : g_samples)
    if (x < 0.001) zeroSeconds++;

  // ── Print results ──

  std::cout << "\n=== Results: " << tcpVariant << " ===\n"
            << "  Total Rx bytes  : " << totalRxBytes << "\n"
            << "  Duration        : " << duration << " s\n"
            << "  Avg throughput  : " << avgThroughput << " Mbps\n"
            << "  Mean (1s bins)  : " << meanThroughput << " Mbps\n"
            << "  Std deviation   : " << stdDev << " Mbps\n"
            << "  Samples         : " << g_samples.size () << "\n"
            << "  Zero-tput secs  : " << zeroSeconds << "\n"
            << "  Link outages    : " << g_outageCount << "\n"
            << "========================\n";

  // ── Save summary CSV ──

  std::string summaryFilename = outputDir + "/summary-" + fileSuffix + ".csv";
  std::ofstream summaryFile (summaryFilename.c_str ());
  summaryFile << "tcp_variant,outage_enabled,swap_type,avg_throughput_mbps,mean_throughput_mbps,"
              << "std_dev_mbps,total_rx_bytes,zero_seconds,outage_count\n";
  summaryFile << tcpVariant << ","
              << (outageEnabled ? "yes" : "no") << ","
              << (!swap1Enabled ? "none" : (swap2Enabled ? "double" : "single")) << ","
              << avgThroughput << ","
              << meanThroughput << ","
              << stdDev << ","
              << totalRxBytes << ","
              << zeroSeconds << ","
              << g_outageCount << "\n";
  summaryFile.close ();

  std::cout << "  Summary CSV     : " << summaryFilename << "\n\n";

  Simulator::Destroy ();
  return 0;
}