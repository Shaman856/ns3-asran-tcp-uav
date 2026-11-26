/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#ifndef TCP_ASRAN_V2_H
#define TCP_ASRAN_V2_H

#include "tcp-congestion-ops.h"   // TcpNewReno lives here in ns-3.46.1
#include "tcp-socket-state.h"

#include "ns3/type-id.h"
#include "ns3/nstime.h"
#include <cstdint>
#include <deque>
#include <utility>

namespace ns3 {

/**
 * TCP ASRAN-v2 (Route-Change & Delay-Aware ASRAN)
 *
 * Extends the original ASRAN algorithm with three safety mechanisms:
 *
 *   1. Sliding-window RTT_base:  Minimum RTT over the last T_win seconds,
 *      adapting to UAV mobility-induced path length changes.
 *
 *   2. Route-change detection:   A sudden RTT step (> rttStepThreshold × 
 *      previous RTT) sets a flag that forces a safety reset on the next
 *      loss event — ssthresh falls back to standard cwnd/2 and the
 *      last_max_cwnd memory is invalidated.
 *
 *   3. Queuing-delay signal:     qdelay = RTT_curr − RTT_base.
 *      If qdelay >= gamma × RTT_base the loss is classified as congestion
 *      and ASRAN boost is suppressed (standard ssthresh, memory frozen).
 *
 * Classification on 3-dup-ACK:
 *   is_route_change = route_change_flag
 *   is_congestion   = (qdelay >= gamma * RTT_base)
 *   is_transient    = (!is_route_change) && (!is_congestion)
 *
 * Threshold adjustment:
 *   ssthresh_std = cwnd / 2
 *
 *   Route change  → ssthresh = ssthresh_std;  last_max_cwnd = 0
 *   Transient     → ssthresh = min(max(ssthresh_std, last_max_cwnd), beta * cwnd)
 *                   last_max_cwnd = cwnd
 *   Congestion    → ssthresh = ssthresh_std;  memory NOT updated
 *
 * On RTO (CA_LOSS): always fall back to NewReno (same as original ASRAN).
 */

class TcpAsranV2 : public TcpNewReno
{
public:
  static TypeId GetTypeId (void);

  TcpAsranV2 ();
  TcpAsranV2 (const TcpAsranV2& other);
  ~TcpAsranV2 () override;

  std::string GetName () const override;
  Ptr<TcpCongestionOps> Fork () override;

  /**
   * Called on every ACK.  We use this to:
   *   - maintain the sliding-window RTT_base
   *   - detect sudden RTT steps (route-change proxy)
   */
  void PktsAcked (Ptr<TcpSocketState> tcb,
                  uint32_t segmentsAcked,
                  const Time& rtt) override;

  uint32_t GetSsThresh (Ptr<const TcpSocketState> tcb,
                        uint32_t bytesInFlight) override;

private:
  // Original ASRAN state 
  uint32_t m_lastMaxCwnd;           //!< Previous peak cwnd (bytes)

  // Sliding-window RTT_base 
  std::deque<std::pair<Time, Time>> m_rttSamples;  //!< (timestamp, rtt)
  Time     m_rttBase;               //!< min RTT over the sliding window
  double   m_tWin;                  //!< Window duration (seconds), default 10

  // Route-change detection
  Time     m_prevRtt;               // Previous ACK's RTT
  bool     m_routeChangeFlag;       // Set when RTT step detected
  double   m_rttStepThreshold;      // Multiplier for step detection, default 2.0

  // Delay / congestion detection 
  double   m_gamma;                 //Delay threshold factor, default 1.5

  // ── Boost cap ──
  double   m_beta;                  // Cap factor, default 0.85

  // ── Statistics (for console logging) ──
  uint32_t m_routeResetCount;       
  uint32_t m_congestionCount;       
  uint32_t m_transientBoostCount;  

  /**
   * Purge RTT samples older than T_win and recompute m_rttBase.
   */
  void UpdateRttBase (const Time& now);
};

} // namespace ns3

#endif // TCP_ASRAN_V2_H
