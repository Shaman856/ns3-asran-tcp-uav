/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#ifndef TCP_ASRAN_H
#define TCP_ASRAN_H

#include "tcp-congestion-ops.h"   // TcpNewReno lives here in ns-3.46.1
#include "tcp-socket-state.h"

#include "ns3/type-id.h"
#include <cstdint>

namespace ns3 {

/**
 * TCP ASRAN (Adaptive Ssthresh Reviser for flying Ad hoc Network)
 *
 * Algorithm 1 — Modified ssthresh calculator:
 *   original_ssthresh = cwnd / 2
 *   new_ssthresh      = max(original_ssthresh, last_max_cwnd)
 *   last_max_cwnd     = cwnd
 *
 * Paper-specific behaviour:
 *   - On 3-dup-ACK (fast retransmit): ASRAN logic applies.
 *   - On RTO (CA_LOSS): fall back to original TCP-NewReno behaviour,
 *   - A minimum ssthresh floor of 2 * MSS is enforced to comply with RFC 5681.
 */

class TcpAsran : public TcpNewReno
{
public:
  static TypeId GetTypeId (void);

  TcpAsran ();
  TcpAsran (const TcpAsran& other);
  ~TcpAsran () override;

  std::string GetName () const override;
  Ptr<TcpCongestionOps> Fork () override;

  uint32_t GetSsThresh (Ptr<const TcpSocketState> tcb,
                        uint32_t bytesInFlight) override;

private:
  // Previous peak cwnd (bytes) observed just before a loss episode.
  uint32_t m_lastMaxCwnd;
};

} // namespace ns3

#endif // TCP_ASRAN_H