#include "air_packet.h"
#include "flood_logic.h"

#include <stdio.h>
#include <string.h>

static int g_fails = 0;

#define EXPECT(cond)                                                                 \
    do {                                                                             \
        if (!(cond)) {                                                               \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);         \
            ++g_fails;                                                               \
        }                                                                            \
    } while (0)

static AirPacket clearPacket() {
    AirPacket p{};
    p.src = 4;
    p.to = 0;
    p.seq = 9;
    p.hops = 3;
    p.hop_start = 3;
    p.audience = Audience::AudBroadcast;
    p.display = true;
    p.payload[0] = 'h';
    p.payload[1] = 'i';
    p.payload_len = 2;
    return p;
}

static bool sameClear(const AirPacket& a, const AirPacket& b) {
    return a.src == b.src && a.to == b.to && a.seq == b.seq && a.hops == b.hops &&
           a.hop_start == b.hop_start && a.audience == b.audience && a.display == b.display &&
           a.payload_len == b.payload_len &&
           memcmp(a.payload, b.payload, a.payload_len) == 0;
}

int main() {
    EXPECT(crc16Ibm(reinterpret_cast<const uint8_t*>("123456789"), 9) == 0x4B37);

    EXPECT(contentionWindow(-20) == 3);
    EXPECT(contentionWindow(10) == 8);
    EXPECT(contentionWindow(-40) == kCwMin);
    EXPECT(contentionWindow(40) == kCwMax);
    EXPECT(contentionWindow(0) == 6);
    EXPECT(kCwMin == 3);
    EXPECT(kCwMax == 8);

    EXPECT(slotTimeMs(9600) == 20);
    EXPECT(slotTimeMs(19200) == 20);
    EXPECT(slotTimeMs(2400) == 80);
    EXPECT(slotTimeMs(0) == 20);
    EXPECT(broadcastAckWaitMs(20) == 287u * 20u);

    EXPECT(!planRelay(NodeRole::Router, 0, 0, true, 20, 1000).relay);
    EXPECT(!planRelay(NodeRole::Client, 0, 0, true, 20, 1000).relay);
    EXPECT(!planRelay(NodeRole::Repeater, -5, 0, true, 20, 1000).relay);
    EXPECT(!planRelay(NodeRole::ClientMute, 0, 5, true, 20, 1000).relay);
    EXPECT(!planRelay(NodeRole::Router, 0, 4, false, 20, 1000).relay);
    EXPECT(shouldDropRelay(NodeRole::ClientMute, 3, true));
    EXPECT(shouldDropRelay(NodeRole::Client, 0, true));
    EXPECT(!shouldDropRelay(NodeRole::Client, 1, true));

    // random_unit 1000. Weaker SNR (CW 3) waits less than stronger SNR (CW 8).
    const RelayDecision weak = planRelay(NodeRole::Client, -20, 3, true, 20, 1000);
    const RelayDecision strong = planRelay(NodeRole::Client, 10, 3, true, 20, 1000);
    EXPECT(weak.relay && strong.relay);
    EXPECT(weak.delay_ms < strong.delay_ms);
    EXPECT(weak.delay_ms == 16u * 20u);     // 2*CWmax + (1000 % 2^3) = 16
    EXPECT(strong.delay_ms == 248u * 20u);  // 16 + (1000 % 256) = 248

    const RelayDecision router_weak = planRelay(NodeRole::Router, -20, 3, true, 20, 1000);
    const RelayDecision router_strong = planRelay(NodeRole::Router, 10, 3, true, 20, 1000);
    EXPECT(router_weak.delay_ms < router_strong.delay_ms);

    const RelayDecision router = planRelay(NodeRole::Router, 0, 4, true, 20, 1000);
    const RelayDecision repeater = planRelay(NodeRole::Repeater, 0, 4, true, 20, 1000);
    const RelayDecision client = planRelay(NodeRole::Client, 0, 4, true, 20, 1000);
    const RelayDecision late = planRelay(NodeRole::RouterLate, 0, 4, true, 20, 1000);
    EXPECT(router.relay && repeater.relay && client.relay && late.relay);
    EXPECT(router.delay_ms < client.delay_ms);
    EXPECT(repeater.delay_ms == router.delay_ms);
    EXPECT(late.delay_ms > client.delay_ms);
    EXPECT(router.delay_ms == 4u * 20u);    // 1000 % (2*6) = 4
    EXPECT(client.delay_ms == 56u * 20u);   // 16 + (1000 % 64) = 56
    EXPECT(late.delay_ms == 72u * 20u);     // client slots + 2*CWmax
    EXPECT(router.cancel_on_heard == false);
    EXPECT(repeater.cancel_on_heard == false);
    EXPECT(client.cancel_on_heard == true);
    EXPECT(late.cancel_on_heard == true);
    EXPECT(!lbtBusy(-100));
    EXPECT(lbtBusy(-99));

    AirPacket original = clearPacket();
    uint8_t frame[kAirMax];
    const size_t n = airEncode(original, frame, sizeof frame);
    EXPECT(n > 0 && n <= kAirMax);
    AirPacket decoded{};
    EXPECT(airDecode(frame, n, decoded));
    EXPECT(sameClear(original, decoded));
    EXPECT(airIsRetry(decoded));

    EXPECT(airEncode(original, nullptr, sizeof frame) == 0);
    original.src = 0;
    EXPECT(airEncode(original, frame, sizeof frame) == 0);
    original = clearPacket();
    original.hops = 8;
    EXPECT(airEncode(original, frame, sizeof frame) == 0);

    AirPacket group{};
    group.src = 2;
    group.to = 0;
    group.seq = 1;
    group.hops = 2;
    group.hop_start = 3;
    group.audience = Audience::AudGroup;
    group.group = 4;
    group.payload[0] = 0xAB;
    group.payload_len = 1;
    group.nonce[0] = 0x11;
    group.nonce[11] = 0x22;
    group.tag[0] = 0x33;
    group.tag[15] = 0x44;
    const size_t gn = airEncode(group, frame, sizeof frame);
    EXPECT(gn > 0);
    AirPacket group_out{};
    EXPECT(airDecode(frame, gn, group_out));
    EXPECT(group_out.audience == Audience::AudGroup);
    EXPECT(group_out.group == 4);
    EXPECT(group_out.hops == 2 && group_out.hop_start == 3);
    EXPECT(group_out.payload_len == 1 && group_out.payload[0] == 0xAB);
    EXPECT(group_out.nonce[0] == 0x11 && group_out.nonce[11] == 0x22);
    EXPECT(group_out.tag[0] == 0x33 && group_out.tag[15] == 0x44);
    EXPECT(!airIsRetry(group_out));

    AirPacket mgmt{};
    mgmt.src = 7;
    mgmt.seq = 8;
    mgmt.hops = 1;
    mgmt.hop_start = 1;
    mgmt.audience = Audience::AudMgmt;
    mgmt.display = true;
    mgmt.payload_len = 0;
    mgmt.nonce[3] = 0x55;
    mgmt.tag[4] = 0x66;
    const size_t mn = airEncode(mgmt, frame, sizeof frame);
    EXPECT(mn > 0);
    AirPacket mgmt_out{};
    EXPECT(airDecode(frame, mn, mgmt_out));
    EXPECT(mgmt_out.audience == Audience::AudMgmt);
    EXPECT(mgmt_out.display);
    EXPECT(mgmt_out.nonce[3] == 0x55 && mgmt_out.tag[4] == 0x66);
    EXPECT(airIsRetry(1, 1));
    EXPECT(!airIsRetry(0, 0));
    EXPECT(!airIsRetry(2, 3));
    EXPECT(airIsRetry(5, 5));

    airSetHops(group, 1);
    EXPECT(group.hops == 1 && group.hop_start == 3);
    const size_t gn2 = airEncode(group, frame, sizeof frame);
    EXPECT(gn2 == gn);
    EXPECT(airSetHops(frame, gn2, 0));
    AirPacket hopped{};
    EXPECT(airDecode(frame, gn2, hopped));
    EXPECT(hopped.hops == 0 && hopped.hop_start == 3);
    EXPECT(hopped.payload[0] == 0xAB && hopped.tag[15] == 0x44);
    EXPECT(!airIsRetry(hopped));

    frame[0] ^= 0xFF;
    EXPECT(!airDecode(frame, gn2, hopped));
    frame[0] ^= 0xFF;
    frame[gn2 - 1] ^= 0xFF;
    EXPECT(!airDecode(frame, gn2, hopped));
    EXPECT(!airDecode(frame, 4, hopped));

    SeenTable seen;
    EXPECT(!seen.observe(1, 7));
    EXPECT(seen.observe(1, 7));
    EXPECT(!seen.observe(1, 8));
    EXPECT(seen.observe(1, 7));
    EXPECT(!seen.observe(2, 7));
    EXPECT(seen.observe(2, 7));
    EXPECT(!seen.observe(1, 10));
    EXPECT(seen.observe(1, 8));

    if (g_fails) {
        fprintf(stderr, "flood_test: %d failure(s)\n", g_fails);
        return 1;
    }
    printf("flood_test ok\n");
    return 0;
}
