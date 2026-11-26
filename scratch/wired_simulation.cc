/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * wired_simulation.cc
 *
 * Wired dumbbell topology for ASRAN evaluation.
 *
 * Topology:
 *   src[0..N-1] --+-- leftRouter ===bottleneck=== rightRouter --+-- dst[0..N-1]
 *
 *   where N = nNodes / 2
 *
 *   Edge links:  100 Mbps, 1 ms
 *   Bottleneck:   10 Mbps, 10 ms
 *
 * Parameters to vary:
 *   --nNodes:        20, 40, 60, 80, 100
 *   --nFlows:        10, 20, 30, 40, 50
 *   --packetsPerSec: 100, 200, 300, 400, 500
 *   --tcpVariant:    TcpNewReno, TcpAsran, TcpAsranV2
 *
 * Metrics (via FlowMonitor):
 *   - Network throughput (Mbps)
 *   - Average end-to-end delay (ms)
 *   - Packet delivery ratio
 *   - Packet drop ratio
 *
 * Quick test:
 *   ./ns3 run "wired_simulation"
 *   ./ns3 run "wired_simulation --tcpVariant=TcpAsran"
 *   ./ns3 run "wired_simulation --nNodes=40 --nFlows=20 --packetsPerSec=300"
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/applications-module.h"
#include "ns3/flow-monitor-module.h"

#include <fstream>
#include <iomanip>
#include <cmath>
#include <sys/stat.h>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("WiredSimulation");

int
main (int argc, char* argv[])
{
  // ── Parameters ──

  std::string tcpVariant  = "TcpNewReno";
  uint32_t nNodes         = 20;
  uint32_t nFlows         = 10;
  uint32_t packetsPerSec  = 100;
  uint32_t packetSize     = 1024;
  double   simDuration    = 30.0;

  CommandLine cmd (__FILE__);
  cmd.AddValue ("tcpVariant",    "TcpNewReno, TcpAsran, or TcpAsranV2", tcpVariant);
  cmd.AddValue ("nNodes",        "Total number of nodes (20-100)",       nNodes);
  cmd.AddValue ("nFlows",        "Number of TCP flows (10-50)",          nFlows);
  cmd.AddValue ("packetsPerSec", "Packets per second per flow (100-500)", packetsPerSec);
  cmd.AddValue ("packetSize",    "Packet size in bytes",                 packetSize);
  cmd.AddValue ("simDuration",   "Simulation duration (s)",              simDuration);
  cmd.Parse (argc, argv);

  // ── Derived values ──

  uint32_t nHalf = nNodes / 2;  // sources = sinks = nHalf (routers are extra)
  if (nFlows > nHalf)
    nFlows = nHalf;  // can't have more flows than source nodes

  double appDataRate = packetsPerSec * packetSize * 8.0;  // bits per second
  std::string dataRateStr = std::to_string ((uint64_t)appDataRate) + "bps";

  double appStart = 1.0;
  double appStop  = simDuration;
  double simStop  = simDuration + 1.0;

  // ── Output directory ──

  std::string outputDir = "scratch/asran-output";
  mkdir (outputDir.c_str (), 0755);

  // ── TCP variant ──

  Config::SetDefault ("ns3::TcpL4Protocol::SocketType",
                      TypeIdValue (TypeId::LookupByName ("ns3::" + tcpVariant)));
  Config::SetDefault ("ns3::TcpSocket::SegmentSize",
                      UintegerValue (packetSize));

  // ── Create nodes ──
  //   Node 0 = left router
  //   Node 1 = right router
  //   Nodes 2 .. nHalf+1 = sources (left side)
  //   Nodes nHalf+2 .. nNodes+1 = destinations (right side)

  NodeContainer allNodes;
  allNodes.Create (2 + nNodes);  // 2 routers + nNodes endpoints

  Ptr<Node> leftRouter  = allNodes.Get (0);
  Ptr<Node> rightRouter = allNodes.Get (1);

  // ── Point-to-point links ──

  PointToPointHelper bottleneckLink;
  bottleneckLink.SetDeviceAttribute ("DataRate", StringValue ("10Mbps"));
  bottleneckLink.SetChannelAttribute ("Delay", StringValue ("10ms"));
  bottleneckLink.SetQueue ("ns3::DropTailQueue", "MaxSize", StringValue ("50p"));

  PointToPointHelper edgeLink;
  edgeLink.SetDeviceAttribute ("DataRate", StringValue ("100Mbps"));
  edgeLink.SetChannelAttribute ("Delay", StringValue ("1ms"));

  // Bottleneck: leftRouter <-> rightRouter
  NetDeviceContainer bottleneckDevices = bottleneckLink.Install (leftRouter, rightRouter);

  // Edge links: sources to leftRouter, destinations to rightRouter
  std::vector<NetDeviceContainer> srcDevices (nHalf);
  std::vector<NetDeviceContainer> dstDevices (nHalf);

  for (uint32_t i = 0; i < nHalf; ++i)
    {
      srcDevices[i] = edgeLink.Install (allNodes.Get (2 + i), leftRouter);
      dstDevices[i] = edgeLink.Install (rightRouter, allNodes.Get (2 + nHalf + i));
    }

  // ── Internet stack ──

  InternetStackHelper internet;
  internet.Install (allNodes);

  // ── IP addressing ──

  Ipv4AddressHelper ipv4;

  // Bottleneck subnet
  ipv4.SetBase ("10.0.0.0", "255.255.255.0");
  ipv4.Assign (bottleneckDevices);

  // Source subnets (10.1.i.0/24)
  std::vector<Ipv4InterfaceContainer> srcInterfaces (nHalf);
  for (uint32_t i = 0; i < nHalf; ++i)
    {
      std::ostringstream base;
      base << "10.1." << i << ".0";
      ipv4.SetBase (base.str ().c_str (), "255.255.255.0");
      srcInterfaces[i] = ipv4.Assign (srcDevices[i]);
    }

  // Destination subnets (10.2.i.0/24)
  std::vector<Ipv4InterfaceContainer> dstInterfaces (nHalf);
  for (uint32_t i = 0; i < nHalf; ++i)
    {
      std::ostringstream base;
      base << "10.2." << i << ".0";
      ipv4.SetBase (base.str ().c_str (), "255.255.255.0");
      dstInterfaces[i] = ipv4.Assign (dstDevices[i]);
    }

  // Populate routing tables
  Ipv4GlobalRoutingHelper::PopulateRoutingTables ();

  // ── Applications: nFlows TCP flows ──

  uint16_t basePort = 9;

  for (uint32_t f = 0; f < nFlows; ++f)
    {
      uint32_t srcIdx = f % nHalf;    // source node index
      uint32_t dstIdx = f % nHalf;    // destination node index
      uint16_t port   = basePort + f;

      // Destination address (right-side interface of destination node)
      Ipv4Address dstAddr = dstInterfaces[dstIdx].GetAddress (1);

      // Sink on destination
      PacketSinkHelper sinkHelper ("ns3::TcpSocketFactory",
          InetSocketAddress (Ipv4Address::GetAny (), port));
      ApplicationContainer sinkApp = sinkHelper.Install (allNodes.Get (2 + nHalf + dstIdx));
      sinkApp.Start (Seconds (0.0));
      sinkApp.Stop (Seconds (simStop));

      // OnOff sender on source
      OnOffHelper senderHelper ("ns3::TcpSocketFactory",
          InetSocketAddress (dstAddr, port));
      senderHelper.SetAttribute ("DataRate", StringValue (dataRateStr));
      senderHelper.SetAttribute ("PacketSize", UintegerValue (packetSize));
      senderHelper.SetAttribute ("OnTime",
          StringValue ("ns3::ConstantRandomVariable[Constant=1]"));
      senderHelper.SetAttribute ("OffTime",
          StringValue ("ns3::ConstantRandomVariable[Constant=0]"));

      ApplicationContainer senderApp = senderHelper.Install (allNodes.Get (2 + srcIdx));
      senderApp.Start (Seconds (appStart + f * 0.01));  // slight stagger
      senderApp.Stop (Seconds (appStop));
    }

  // ── Flow Monitor ──

  FlowMonitorHelper flowMonHelper;
  Ptr<FlowMonitor> flowMon = flowMonHelper.InstallAll ();

  // ── Print configuration ──

  std::cout << "\n=== Wired Simulation ===\n"
            << "  TCP variant     : " << tcpVariant << "\n"
            << "  Total nodes     : " << (2 + nNodes) << " (" << nHalf
            << " sources + " << nHalf << " sinks + 2 routers)\n"
            << "  Flows           : " << nFlows << "\n"
            << "  Packets/sec     : " << packetsPerSec << " (" << dataRateStr << " per flow)\n"
            << "  Packet size     : " << packetSize << " B\n"
            << "  Bottleneck      : 10 Mbps, 10 ms\n"
            << "  Edge links      : 100 Mbps, 1 ms\n"
            << "  Sim duration    : " << simDuration << " s\n"
            << "========================\n\n";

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

  // ── Print results ──

  std::cout << "\n=== Results: " << tcpVariant << " ===\n"
            << "  Throughput      : " << totalThroughput << " Mbps\n"
            << "  Avg delay       : " << avgDelay << " ms\n"
            << "  Delivery ratio  : " << pdr << "\n"
            << "  Drop ratio      : " << dropRatio << "\n"
            << "  Tx packets      : " << totalTxPackets << "\n"
            << "  Rx packets      : " << totalRxPackets << "\n"
            << "  Lost packets    : " << totalLostPackets << "\n"
            << "  Flows monitored : " << flowCount << "\n"
            << "========================\n";

  // ── Save summary CSV (append mode) ──

  std::string summaryFile = outputDir + "/wired-results.csv";

  bool fileExists = false;
  {
    std::ifstream check (summaryFile.c_str ());
    fileExists = check.good ();
  }

  std::ofstream csv (summaryFile.c_str (), std::ios::app);
  if (!fileExists)
    {
      csv << "tcp_variant,nNodes,nFlows,packetsPerSec,throughput_mbps,"
          << "avg_delay_ms,delivery_ratio,drop_ratio\n";
    }
  csv << tcpVariant << ","
      << nNodes << ","
      << nFlows << ","
      << packetsPerSec << ","
      << totalThroughput << ","
      << avgDelay << ","
      << pdr << ","
      << dropRatio << "\n";
  csv.close ();

  std::cout << "  Results appended to: " << summaryFile << "\n\n";

  Simulator::Destroy ();
  return 0;
}