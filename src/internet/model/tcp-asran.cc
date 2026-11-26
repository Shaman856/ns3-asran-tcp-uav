/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#include "tcp-asran.h"

#include "ns3/log.h"
#include "ns3/object.h"
#include "ns3/simulator.h"
#include <algorithm>
#include <iostream>
#include <iomanip>

namespace ns3 {

NS_LOG_COMPONENT_DEFINE ("TcpAsran");
NS_OBJECT_ENSURE_REGISTERED (TcpAsran);

TypeId
TcpAsran::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::TcpAsran")
    .SetParent<TcpNewReno> ()
    .SetGroupName ("Internet")
    .AddConstructor<TcpAsran> ();
  return tid;
}

TcpAsran::TcpAsran ()
  : TcpNewReno (),
    m_lastMaxCwnd (0)
{
  NS_LOG_FUNCTION (this);
}

TcpAsran::TcpAsran (const TcpAsran& other)
  : TcpNewReno (other),
    m_lastMaxCwnd (other.m_lastMaxCwnd)
{
  NS_LOG_FUNCTION (this);
}

TcpAsran::~TcpAsran ()
{
  NS_LOG_FUNCTION (this);
}

std::string
TcpAsran::GetName () const
{
  return "TcpAsran";
}

Ptr<TcpCongestionOps>
TcpAsran::Fork ()
{
  return CreateObject<TcpAsran> (*this);
}

uint32_t
TcpAsran::GetSsThresh (Ptr<const TcpSocketState> tcb, uint32_t bytesInFlight)
{
  NS_LOG_FUNCTION (this << tcb << bytesInFlight);

  const uint32_t currentMaxCwnd = static_cast<uint32_t> (tcb->m_cWnd);

  // Standard NewReno ssthresh: half of current cwnd
  const uint32_t originalSsThresh = currentMaxCwnd / 2;

  double nowSec = Simulator::Now ().GetSeconds ();

  // RTO (CA_LOSS) path —

  if (tcb->m_congState == TcpSocketState::CA_LOSS)
    {
      std::cout << "  [ASRAN t=" << std::fixed << std::setprecision (3) << nowSec
                << "] RTO/CA_LOSS: cwnd=" << currentMaxCwnd
                << " B, ssthresh=" << originalSsThresh
                << " B (NewReno fallback), saving last_max_cwnd=" << currentMaxCwnd
                << " B\n";
      m_lastMaxCwnd = currentMaxCwnd;
      return originalSsThresh;
    }

  // 3-dup-ACK (fast retransmit) path — ASRAN Algorithm 1:
  //   recalculated_ssthresh = max(original_ssthresh, last_max_cwnd)

  const uint32_t recalculatedSsThresh =
      std::max (originalSsThresh, m_lastMaxCwnd);

  // Determine if ASRAN boosted the ssthresh
  bool asranActivated = (m_lastMaxCwnd > originalSsThresh);

  std::cout << "  [ASRAN t=" << std::fixed << std::setprecision (3) << nowSec
            << "] 3-DUP-ACK: cwnd=" << currentMaxCwnd
            << " B, original_ssthresh=" << originalSsThresh
            << " B, last_max_cwnd=" << m_lastMaxCwnd
            << " B -> recalc_ssthresh=" << recalculatedSsThresh
            << " B " << (asranActivated ? "[ASRAN BOOST — slow-start extended]"
                                         : "[no boost — congestion avoidance]")
            << "\n";

  NS_LOG_INFO ("ASRAN ssthresh: original=" << originalSsThresh
               << " B, last_max_cwnd=" << m_lastMaxCwnd
               << " B -> new ssthresh=" << recalculatedSsThresh << " B");

  // Critical ASRAN state update (Algorithm 1, line 5):
  m_lastMaxCwnd = currentMaxCwnd;

  return recalculatedSsThresh;
}

} // namespace ns3