/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#include "tcp-asran-v2.h"

#include "ns3/log.h"
#include "ns3/object.h"
#include "ns3/simulator.h"
#include "ns3/double.h"
#include <algorithm>
#include <iostream>
#include <iomanip>

namespace ns3 {

NS_LOG_COMPONENT_DEFINE ("TcpAsranV2");
NS_OBJECT_ENSURE_REGISTERED (TcpAsranV2);

TypeId
TcpAsranV2::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::TcpAsranV2")
    .SetParent<TcpNewReno> ()
    .SetGroupName ("Internet")
    .AddConstructor<TcpAsranV2> ()
    .AddAttribute ("Twin",
                   "Sliding window duration (seconds) for RTT_base computation.",
                   DoubleValue (10.0),
                   MakeDoubleAccessor (&TcpAsranV2::m_tWin),
                   MakeDoubleChecker<double> (1.0, 120.0))
    .AddAttribute ("Gamma",
                   "Delay threshold factor. Congestion detected when "
                   "qdelay >= Gamma * RTT_base.",
                   DoubleValue (1.5),
                   MakeDoubleAccessor (&TcpAsranV2::m_gamma),
                   MakeDoubleChecker<double> (0.1, 10.0))
    .AddAttribute ("Beta",
                   "Cap factor. Boosted ssthresh is capped at Beta * cwnd.",
                   DoubleValue (0.85),
                   MakeDoubleAccessor (&TcpAsranV2::m_beta),
                   MakeDoubleChecker<double> (0.5, 1.0))
    .AddAttribute ("RttStepThreshold",
                   "RTT jump multiplier for route-change detection. "
                   "Route change flagged when RTT > threshold * prev_RTT.",
                   DoubleValue (2.0),
                   MakeDoubleAccessor (&TcpAsranV2::m_rttStepThreshold),
                   MakeDoubleChecker<double> (1.2, 10.0));
  return tid;
}

TcpAsranV2::TcpAsranV2 ()
  : TcpNewReno (),
    m_lastMaxCwnd (0),
    m_rttBase (Time::Max ()),
    m_tWin (10.0),
    m_prevRtt (Seconds (0)),
    m_routeChangeFlag (false),
    m_rttStepThreshold (2.0),
    m_gamma (1.5),
    m_beta (0.85),
    m_routeResetCount (0),
    m_congestionCount (0),
    m_transientBoostCount (0)
{
  NS_LOG_FUNCTION (this);
}

TcpAsranV2::TcpAsranV2 (const TcpAsranV2& other)
  : TcpNewReno (other),
    m_lastMaxCwnd (other.m_lastMaxCwnd),
    m_rttSamples (other.m_rttSamples),
    m_rttBase (other.m_rttBase),
    m_tWin (other.m_tWin),
    m_prevRtt (other.m_prevRtt),
    m_routeChangeFlag (other.m_routeChangeFlag),
    m_rttStepThreshold (other.m_rttStepThreshold),
    m_gamma (other.m_gamma),
    m_beta (other.m_beta),
    m_routeResetCount (other.m_routeResetCount),
    m_congestionCount (other.m_congestionCount),
    m_transientBoostCount (other.m_transientBoostCount)
{
  NS_LOG_FUNCTION (this);
}

TcpAsranV2::~TcpAsranV2 ()
{
  NS_LOG_FUNCTION (this);
}

std::string
TcpAsranV2::GetName () const
{
  return "TcpAsranV2";
}

Ptr<TcpCongestionOps>
TcpAsranV2::Fork ()
{
  return CreateObject<TcpAsranV2> (*this);
}

// Sliding-window RTT_base maintenance
void
TcpAsranV2::UpdateRttBase (const Time& now)
{
  // Evict samples older than T_win
  Time windowStart = now - Seconds (m_tWin);
  while (!m_rttSamples.empty ()
         && m_rttSamples.front ().first < windowStart)
    {
      m_rttSamples.pop_front ();
    }

  // Recompute min
  m_rttBase = Time::Max ();
  for (const auto& sample : m_rttSamples)
    {
      if (sample.second < m_rttBase)
        m_rttBase = sample.second;
    }
}

// PktsAcked — called on every ACK
void
TcpAsranV2::PktsAcked (Ptr<TcpSocketState> tcb,
                        uint32_t segmentsAcked,
                        const Time& rtt)
{
  NS_LOG_FUNCTION (this << tcb << segmentsAcked << rtt);

  // Let parent do its work first
  TcpNewReno::PktsAcked (tcb, segmentsAcked, rtt);

  // Ignore invalid / zero RTT samples
  if (rtt.IsZero () || rtt.IsNegative ())
    return;

  Time now = Simulator::Now ();

  // 1. Push this sample into the sliding window
  m_rttSamples.push_back (std::make_pair (now, rtt));

  // 2. Purge old samples and recompute RTT_base
  UpdateRttBase (now);

  // 3. Route-change detection via RTT step
  //    Only check if we have a valid previous RTT
  if (m_prevRtt > Seconds (0))
    {
      double ratio = rtt.GetSeconds () / m_prevRtt.GetSeconds ();
      if (ratio >= m_rttStepThreshold)
        {
          if (!m_routeChangeFlag)
            {
              std::cout << "  [ASRANv2 t=" << std::fixed
                        << std::setprecision (3) << now.GetSeconds ()
                        << "] ROUTE-CHANGE detected: RTT jumped "
                        << std::setprecision (1) << ratio << "x ("
                        << std::setprecision (3)
                        << (m_prevRtt.GetMilliSeconds ()) << " ms -> "
                        << (rtt.GetMilliSeconds ()) << " ms)\n";
            }
          m_routeChangeFlag = true;
        }
    }

  // 4. Update previous RTT
  m_prevRtt = rtt;
}

// GetSsThresh — the 3-branch classification logic


uint32_t
TcpAsranV2::GetSsThresh (Ptr<const TcpSocketState> tcb,
                          uint32_t bytesInFlight)
{
  NS_LOG_FUNCTION (this << tcb << bytesInFlight);

  const uint32_t cwnd    = static_cast<uint32_t> (tcb->m_cWnd);

  // Standard NewReno ssthresh
  const uint32_t ssthreshStd = cwnd / 2;

  double nowSec = Simulator::Now ().GetSeconds ();

  // ── RTO (CA_LOSS): always fall back to NewReno ──
  if (tcb->m_congState == TcpSocketState::CA_LOSS)
    {
      std::cout << "  [ASRANv2 t=" << std::fixed << std::setprecision (3)
                << nowSec << "] RTO/CA_LOSS: cwnd=" << cwnd
                << " B, ssthresh=" << ssthreshStd
                << " B (NewReno fallback)\n";
      // On RTO, also invalidate memory (more conservative than v1)
      m_lastMaxCwnd = 0;
      m_routeChangeFlag = false;
      return ssthreshStd;
    }

  // ── 3-dup-ACK path: classify and decide ──

  // Compute queuing delay
  double qdelay_ms = 0.0;
  bool   isCongestion   = false;
  bool   isRouteChange  = m_routeChangeFlag;
  bool   isTransient    = false;

  if (m_rttBase < Time::Max () && m_prevRtt > Seconds (0))
    {
      qdelay_ms = m_prevRtt.GetMilliSeconds () - m_rttBase.GetMilliSeconds ();
      if (qdelay_ms < 0) qdelay_ms = 0;

      double threshold_ms = m_gamma * m_rttBase.GetMilliSeconds ();
      isCongestion = (qdelay_ms >= threshold_ms);
    }

  isTransient = (!isRouteChange) && (!isCongestion);

  uint32_t finalSsThresh = ssthreshStd;
  std::string classification;

  if (isRouteChange)
    {
      // ── Branch 1: Route change — Safety first ──
      finalSsThresh = ssthreshStd;
      m_lastMaxCwnd = 0;            // Invalidate memory
      m_routeChangeFlag = false;    // Reset flag (consumed)
      m_routeResetCount++;
      classification = "ROUTE-CHANGE RESET — memory invalidated";
    }
  else if (isTransient)
    {
      //  Branch 2: Transient link instability 
      uint32_t boosted = std::max (ssthreshStd, m_lastMaxCwnd);
      uint32_t capped  = static_cast<uint32_t> (m_beta * cwnd);
      finalSsThresh = std::min (boosted, capped);
      m_lastMaxCwnd = cwnd;          // Update memory
      m_transientBoostCount++;
      classification = "TRANSIENT BOOST (capped)";
    }
  else
    {
      // ── Branch 3: Likely congestion — standard ssthresh ──
      finalSsThresh = ssthreshStd;
      // Do NOT update m_lastMaxCwnd — freeze memory
      m_congestionCount++;
      classification = "CONGESTION — boost suppressed";
    }

  std::cout << "  [ASRANv2 t=" << std::fixed << std::setprecision (3) << nowSec
            << "] 3-DUP-ACK: cwnd=" << cwnd
            << " B, ssthresh_std=" << ssthreshStd
            << " B, last_max_cwnd=" << m_lastMaxCwnd
            << " B, qdelay=" << std::setprecision (1) << qdelay_ms
            << " ms, rtt_base="
            << (m_rttBase < Time::Max ()
                ? std::to_string (static_cast<int> (m_rttBase.GetMilliSeconds ()))
                : "N/A")
            << " ms -> ssthresh=" << finalSsThresh
            << " B [" << classification << "]"
            << " (resets=" << m_routeResetCount
            << " boosts=" << m_transientBoostCount
            << " congest=" << m_congestionCount << ")\n";

  NS_LOG_INFO ("ASRANv2: ssthresh_std=" << ssthreshStd
               << " B, last_max_cwnd=" << m_lastMaxCwnd
               << " B, qdelay=" << qdelay_ms
               << " ms -> final=" << finalSsThresh << " B"
               << " [" << classification << "]");

  return finalSsThresh;
}

} // namespace ns3