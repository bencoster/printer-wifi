/* SPDX-License-Identifier: BSD-3-Clause
 * Wi-Fi types and calls that third_party/rtw88 expects, written for this
 * project. On-air constants come from IEEE 802.11; the other numbers are ours. */
#ifndef PRINTERWIFI_SHIM_WIFI_H
#define PRINTERWIFI_SHIM_WIFI_H
#include "kernel.h"

#define IEEE80211_NUM_ACS 4
#define IEEE80211_NUM_TIDS 16
#define IEEE80211_MAX_SSID_LEN 32
#define IEEE80211_MAX_DATA_LEN 2304
#define IEEE80211_SCTL_SEQ 0xfff0
#define IEEE80211_MAX_CHAINS 4
#define FCS_LEN 4
#define WLAN_CIPHER_SUITE_WEP40 0x000fac01
#define WLAN_CIPHER_SUITE_TKIP 0x000fac02
#define WLAN_CIPHER_SUITE_CCMP 0x000fac04
#define WLAN_CIPHER_SUITE_WEP104 0x000fac05

enum ieee80211_ac_numbers { IEEE80211_AC_VO, IEEE80211_AC_VI, IEEE80211_AC_BE, IEEE80211_AC_BK };
enum nl80211_band { NL80211_BAND_2GHZ, NL80211_BAND_5GHZ, NL80211_BAND_60GHZ, NL80211_BAND_6GHZ, NUM_NL80211_BANDS };
enum nl80211_iftype { NL80211_IFTYPE_UNSPECIFIED, NL80211_IFTYPE_ADHOC, NL80211_IFTYPE_STATION, NL80211_IFTYPE_AP,
	NL80211_IFTYPE_AP_VLAN, NL80211_IFTYPE_WDS, NL80211_IFTYPE_MONITOR, NL80211_IFTYPE_MESH_POINT };
enum nl80211_chan_width { NL80211_CHAN_WIDTH_20_NOHT, NL80211_CHAN_WIDTH_20, NL80211_CHAN_WIDTH_40, NL80211_CHAN_WIDTH_80 };
enum nl80211_dfs_regions { NL80211_DFS_UNSET, NL80211_DFS_FCC, NL80211_DFS_ETSI, NL80211_DFS_JP };
enum nl80211_reg_initiator { NL80211_REGDOM_SET_BY_CORE, NL80211_REGDOM_SET_BY_USER, NL80211_REGDOM_SET_BY_DRIVER };
enum nl80211_cqm_rssi_threshold_event { NL80211_CQM_RSSI_THRESHOLD_EVENT_LOW, NL80211_CQM_RSSI_THRESHOLD_EVENT_HIGH };
enum { NL80211_EXT_FEATURE_CAN_REPLACE_PTK0, NL80211_EXT_FEATURE_SCAN_RANDOM_SN, NL80211_EXT_FEATURE_SET_SCAN_DWELL };
enum { NL80211_FEATURE_SCAN_RANDOM_MAC_ADDR = 1, NL80211_SCAN_FLAG_RANDOM_ADDR = 1, NL80211_SCAN_FLAG_RANDOM_SN = 2 };
enum { WIPHY_FLAG_SUPPORTS_TDLS = 1, WIPHY_FLAG_TDLS_EXTERNAL_SETUP = 2 };
enum { REGULATORY_STRICT_REG = 1, REGULATORY_COUNTRY_IE_IGNORE = 2 };
enum { NL80211_SAR_TYPE_POWER };
enum { IEEE80211_CHAN_NO_IR = 1, IEEE80211_CHAN_RADAR = 2, IEEE80211_CHAN_NO_HT40PLUS = 4, IEEE80211_CHAN_NO_HT40MINUS = 8, IEEE80211_CHAN_NO_80MHZ = 16 };
enum { IEEE80211_CONF_IDLE = 1 };
enum { IEEE80211_KEY_FLAG_PAIRWISE = 1 };
enum { IEEE80211_IFACE_ITER_NORMAL };
enum ieee80211_smps_mode { IEEE80211_SMPS_AUTOMATIC, IEEE80211_SMPS_OFF, IEEE80211_SMPS_STATIC, IEEE80211_SMPS_DYNAMIC };
enum ieee80211_sta_rx_bandwidth { IEEE80211_STA_RX_BW_20, IEEE80211_STA_RX_BW_40, IEEE80211_STA_RX_BW_80 };
enum { RX_ENC_LEGACY, RX_ENC_HT, RX_ENC_VHT };
enum rate_info_bw { RATE_INFO_BW_20, RATE_INFO_BW_40, RATE_INFO_BW_80 };
enum { RATE_INFO_FLAGS_MCS = 1, RATE_INFO_FLAGS_VHT_MCS = 2, RATE_INFO_FLAGS_SHORT_GI = 4 };
enum { RX_FLAG_FAILED_FCS_CRC = 1, RX_FLAG_DECRYPTED = 2, RX_FLAG_MACTIME_START = 4, RX_FLAG_NO_SIGNAL_VAL = 8, RX_FLAG_NO_PSDU = 16 };
enum { IEEE80211_TX_CTL_REQ_TX_STATUS = 1, IEEE80211_TX_CTL_NO_ACK = 2, IEEE80211_TX_STAT_ACK = 4, IEEE80211_TX_CTL_AMPDU = 8,
	IEEE80211_TX_STAT_NOACK_TRANSMITTED = 16 };

/* HT and VHT capability bits (IEEE 802.11) */
#define IEEE80211_HT_CAP_LDPC_CODING 0x0001
#define IEEE80211_HT_CAP_SUP_WIDTH_20_40 0x0002
#define IEEE80211_HT_CAP_SGI_20 0x0020
#define IEEE80211_HT_CAP_SGI_40 0x0040
#define IEEE80211_HT_CAP_TX_STBC 0x0080
#define IEEE80211_HT_CAP_RX_STBC 0x0300
#define IEEE80211_HT_CAP_RX_STBC_SHIFT 8
#define IEEE80211_HT_CAP_MAX_AMSDU 0x0800
#define IEEE80211_HT_CAP_DSSSCCK40 0x1000
#define IEEE80211_HT_MCS_TX_DEFINED 0x01
#define IEEE80211_HT_MAX_AMPDU_64K 3
#define IEEE80211_HT_MPDU_DENSITY_16 7
#define IEEE80211_VHT_CAP_MAX_MPDU_LENGTH_11454 0x00000002
#define IEEE80211_VHT_CAP_RXLDPC 0x00000010
#define IEEE80211_VHT_CAP_SHORT_GI_80 0x00000020
#define IEEE80211_VHT_CAP_TXSTBC 0x00000080
#define IEEE80211_VHT_CAP_RXSTBC_1 0x00000100
#define IEEE80211_VHT_CAP_RXSTBC_MASK 0x00000700
#define IEEE80211_VHT_CAP_SU_BEAMFORMER_CAPABLE 0x00000800
#define IEEE80211_VHT_CAP_SU_BEAMFORMEE_CAPABLE 0x00001000
#define IEEE80211_VHT_CAP_BEAMFORMEE_STS_SHIFT 13
#define IEEE80211_VHT_CAP_SOUNDING_DIMENSIONS_SHIFT 16
#define IEEE80211_VHT_CAP_SOUNDING_DIMENSIONS_MASK (7 << 16)
#define IEEE80211_VHT_CAP_MU_BEAMFORMER_CAPABLE 0x00080000
#define IEEE80211_VHT_CAP_MU_BEAMFORMEE_CAPABLE 0x00100000
#define IEEE80211_VHT_CAP_HTC_VHT 0x00400000
#define IEEE80211_VHT_CAP_MAX_A_MPDU_LENGTH_EXPONENT_MASK 0x03800000
#define IEEE80211_VHT_MCS_SUPPORT_0_7 0
#define IEEE80211_VHT_MCS_SUPPORT_0_8 1
#define IEEE80211_VHT_MCS_SUPPORT_0_9 2
#define IEEE80211_VHT_MCS_NOT_SUPPORTED 3

/* frames */
struct ieee80211_hdr { __le16 frame_control, duration_id; u8 addr1[6], addr2[6], addr3[6]; __le16 seq_ctrl; u8 addr4[6]; } __packed;
struct ieee80211_hdr_3addr { __le16 frame_control, duration_id; u8 addr1[6], addr2[6], addr3[6]; __le16 seq_ctrl; } __packed;
struct ieee80211_mgmt {
	__le16 frame_control, duration; u8 da[6], sa[6], bssid[6]; __le16 seq_ctrl;
	union {
		struct { __le64 timestamp; __le16 beacon_int, capab_info; u8 variable[]; } __packed beacon;
		struct { __le64 timestamp; __le16 beacon_int, capab_info; u8 variable[]; } __packed probe_resp;
	} u;
} __packed;
#define SHIM_FC(name, mask, val) static inline bool name(__le16 fc) { return (fc & (mask)) == (val); }
SHIM_FC(ieee80211_is_mgmt, 0x000c, 0x0000) SHIM_FC(ieee80211_is_ctl, 0x000c, 0x0004)
SHIM_FC(ieee80211_is_data, 0x000c, 0x0008) SHIM_FC(ieee80211_is_beacon, 0x00fc, 0x0080)
SHIM_FC(ieee80211_is_probe_resp, 0x00fc, 0x0050) SHIM_FC(ieee80211_is_nullfunc, 0x00fc, 0x0048)
SHIM_FC(ieee80211_is_data_qos, 0x008c, 0x0088)
static inline bool ieee80211_has_tods(__le16 fc) { return fc & 0x0100; }
static inline bool ieee80211_has_fromds(__le16 fc) { return fc & 0x0200; }

/* radio configuration */
struct ieee80211_channel { enum nl80211_band band; u32 center_freq; u16 hw_value; u32 flags; int max_power; };
struct ieee80211_rate { u32 flags; u16 bitrate, hw_value, hw_value_short; };
struct ieee80211_mcs_info { u8 rx_mask[10]; __le16 rx_highest; u8 tx_params; u8 reserved[3]; } __packed;
struct ieee80211_sta_ht_cap { u16 cap; bool ht_supported; u8 ampdu_factor, ampdu_density; struct ieee80211_mcs_info mcs; };
struct ieee80211_vht_mcs_info { __le16 rx_mcs_map, rx_highest, tx_mcs_map, tx_highest; };
struct ieee80211_sta_vht_cap { bool vht_supported; u32 cap; struct ieee80211_vht_mcs_info vht_mcs; };
struct ieee80211_supported_band { struct ieee80211_channel *channels; struct ieee80211_rate *bitrates; enum nl80211_band band;
	int n_channels, n_bitrates; struct ieee80211_sta_ht_cap ht_cap; struct ieee80211_sta_vht_cap vht_cap; };
struct cfg80211_chan_def { struct ieee80211_channel *chan; enum nl80211_chan_width width; u32 center_freq1, center_freq2; };
struct ieee80211_conf { u32 flags; struct cfg80211_chan_def chandef; };
struct cfg80211_sar_freq_ranges { u32 start_freq, end_freq; };
struct cfg80211_sar_capa { int type; u32 num_freq_ranges; const struct cfg80211_sar_freq_ranges *freq_ranges; };
struct cfg80211_sar_sub_specs { s32 power; u32 freq_range_index; };
struct cfg80211_sar_specs { int type; u32 num_sub_specs; struct cfg80211_sar_sub_specs sub_specs[]; };
struct ieee80211_iface_limit { u16 max; u16 types; };
struct ieee80211_iface_combination { const struct ieee80211_iface_limit *limits; u32 num_different_channels; u16 max_interfaces; u8 n_limits; };
struct regulatory_request { enum nl80211_reg_initiator initiator; enum nl80211_dfs_regions dfs_region; char alpha2[3]; };
struct wiphy_wowlan_support { int unused; };
struct cfg80211_wowlan { int unused; };
struct wiphy {
	struct ieee80211_supported_band *bands[NUM_NL80211_BANDS];
	u32 interface_modes, rts_threshold, available_antennas_tx, available_antennas_rx, flags, features, regulatory_flags;
	int max_scan_ssids, max_scan_ie_len, max_sched_scan_ssids, n_iface_combinations;
	const struct ieee80211_iface_combination *iface_combinations;
	const struct cfg80211_sar_capa *sar_capa;
	const struct wiphy_wowlan_support *wowlan;
	void (*reg_notifier)(struct wiphy *, struct regulatory_request *);
	u8 perm_addr[6];
	struct ieee80211_hw *hw;
};
struct ieee80211_hw { /* ours: the single interface, its beacon and who hears transmit reports */
	struct ieee80211_vif *shim_vif; const u8 *shim_beacon; u32 shim_beacon_len;

	struct ieee80211_conf conf; struct wiphy *wiphy; void *priv; struct device *dev;
	unsigned extra_tx_headroom; u16 queues; int txq_data_size, sta_data_size, vif_data_size;
	u16 max_listen_interval, max_tx_fragments;
	u8 max_rates, max_rate_tries;
};
#define wiphy_to_ieee80211_hw(w) ((w)->hw)
#define wiphy_name(w) "printerwifi"
#define wiphy_ext_feature_set(w, f) ((void)(w))
#define ieee80211_hw_set(hw, f) ((void)(hw))
#define SET_IEEE80211_PERM_ADDR(hw, a) ether_addr_copy((hw)->wiphy->perm_addr, a)
#define SET_IEEE80211_DEV(hw, d) ((hw)->dev = (d))
#define regulatory_hint(w, a) ((void)(w), (void)(a), 0)

/* interfaces, stations, queues */
struct ieee80211_tx_queue_params { u16 txop, cw_min, cw_max; u8 aifs; bool acm, uapsd; };
struct cfg80211_ssid { u8 ssid[32]; u8 ssid_len; };
struct ieee80211_mu_group { u8 membership[8], position[16]; };
struct ieee80211_bss_conf { const u8 *bssid; bool enable_beacon, use_short_slot, use_short_preamble, use_cts_prot, he_support;
	u16 beacon_int; u8 dtim_period; u32 basic_rates; int cqm_rssi_thold; u32 cqm_rssi_hyst; struct ieee80211_mu_group mu_group;
	struct { struct cfg80211_chan_def oper; } chanreq; };
struct ieee80211_vif_cfg { bool assoc, ps; u16 aid; u8 ssid[32]; size_t ssid_len; };
struct ieee80211_vif { enum nl80211_iftype type; struct ieee80211_bss_conf bss_conf; struct ieee80211_vif_cfg cfg; u8 addr[6];
	bool p2p; struct ieee80211_txq *txq; u8 drv_priv[] __aligned(8); };
struct ieee80211_link_sta { struct ieee80211_sta_ht_cap ht_cap; struct ieee80211_sta_vht_cap vht_cap;
	u32 supp_rates[NUM_NL80211_BANDS]; enum ieee80211_sta_rx_bandwidth bandwidth; u8 rx_nss; enum ieee80211_smps_mode smps_mode;
	struct { u16 max_rc_amsdu_len; } agg; };
struct ieee80211_sta { u8 addr[6]; u16 aid; bool wme, tdls; struct ieee80211_link_sta deflink;
	struct ieee80211_txq *txq[IEEE80211_NUM_TIDS + 1]; u8 drv_priv[] __aligned(8); };
struct ieee80211_txq { struct ieee80211_vif *vif; struct ieee80211_sta *sta; u8 tid, ac; u8 drv_priv[] __aligned(8); };
struct ieee80211_key_conf { u32 cipher; u8 hw_key_idx; s8 keyidx; u32 flags; u8 keylen; u8 key[32]; };
struct rate_info { u8 flags, mcs; u16 legacy; u8 nss, bw; };
u32 cfg80211_calculate_bitrate(struct rate_info *r);
struct cfg80211_bitrate_mask { struct { u32 legacy; u8 ht_mcs[10]; u16 vht_mcs[8]; } control[NUM_NL80211_BANDS]; };

/* scan requests: only so the unused scan-offload code compiles */
struct cfg80211_scan_request { struct cfg80211_ssid *ssids; int n_ssids; u32 n_channels; const u8 *ie; size_t ie_len; u16 duration;
	bool duration_mandatory, no_cck; u32 flags; u8 mac_addr[6], mac_addr_mask[6]; struct ieee80211_channel *channels[]; };
struct ieee80211_scan_ies { const u8 *ies[NUM_NL80211_BANDS]; size_t len[NUM_NL80211_BANDS]; const u8 *common_ies; size_t common_ie_len; };
struct ieee80211_scan_request { struct ieee80211_scan_ies ies; struct cfg80211_scan_request req; };
struct cfg80211_scan_info { bool aborted; };
struct cfg80211_match_set { struct cfg80211_ssid ssid; };
struct cfg80211_sched_scan_plan { u32 interval, iterations; };

/* per-frame data */
struct ieee80211_rx_status { u64 mactime; u16 freq; u8 band; u32 flag; u8 encoding, bw, rate_idx, nss, antenna; s8 signal; u8 chains; s8 chain_signal[IEEE80211_MAX_CHAINS]; };
struct ieee80211_tx_rate { s8 idx; u8 count, flags; };
struct ieee80211_tx_info { u32 flags; u8 band, hw_queue;
	union {
		struct { struct ieee80211_tx_rate rates[4]; s8 rts_cts_rate_idx; bool use_rts, use_cts_prot, short_preamble;
			struct ieee80211_vif *vif; struct ieee80211_key_conf *hw_key; u32 flags; } control;
		struct { struct ieee80211_tx_rate rates[4]; void *status_driver_data[4]; } status;
	}; };
struct ieee80211_tx_control { struct ieee80211_sta *sta; };
#define IEEE80211_SKB_CB(s) ((struct ieee80211_tx_info *)(s)->cb)
#define IEEE80211_SKB_RXCB(s) ((struct ieee80211_rx_status *)(s)->cb)
_Static_assert(sizeof(struct ieee80211_tx_info) <= sizeof(((struct sk_buff *)0)->cb), "tx info must fit");
_Static_assert(sizeof(struct ieee80211_rx_status) <= sizeof(((struct sk_buff *)0)->cb), "rx status must fit");
static inline void ieee80211_tx_info_clear_status(struct ieee80211_tx_info *i) { memset(&i->status, 0, sizeof(i->status)); }
#define ieee80211_get_tid(h) (((const u8 *)(h))[24] & 15)
struct ieee80211_ops { int unused; };

/* calls into the 802.11 stack; see wifi.c */
static inline int ieee80211_register_hw(struct ieee80211_hw *hw) { (void)hw; return 0; }
static inline void ieee80211_unregister_hw(struct ieee80211_hw *hw) { (void)hw; }
#define ieee80211_queue_work(hw, w) ((void)(hw), shim_queue(w, 0))
#define ieee80211_queue_delayed_work(hw, w, d) ((void)(hw), shim_queue(&(w)->work, d))
static inline int ieee80211_channel_to_frequency(int ch, enum nl80211_band b)
{ return b == NL80211_BAND_2GHZ ? (ch == 14 ? 2484 : 2407 + ch * 5) : 5000 + ch * 5; }
int cfg80211_get_ies_channel_number(const u8 *ie, size_t len, enum nl80211_band band);
static inline bool cfg80211_ssid_eq(struct cfg80211_ssid *a, struct cfg80211_ssid *b)
{ return a->ssid_len == b->ssid_len && !memcmp(a->ssid, b->ssid, a->ssid_len); }
struct ieee80211_sta *ieee80211_find_sta(struct ieee80211_vif *vif, const u8 *addr);
struct ieee80211_sta *ieee80211_find_sta_by_ifaddr(struct ieee80211_hw *hw, const u8 *addr, const u8 *local);
void ieee80211_iterate_active_interfaces_atomic(struct ieee80211_hw *hw, u32 f, void (*it)(void *, u8 *, struct ieee80211_vif *), void *d);
void ieee80211_iterate_active_interfaces(struct ieee80211_hw *hw, u32 f, void (*it)(void *, u8 *, struct ieee80211_vif *), void *d);
void ieee80211_iterate_stations_atomic(struct ieee80211_hw *hw, void (*it)(void *, struct ieee80211_sta *), void *d);
void ieee80211_iter_keys(struct ieee80211_hw *hw, struct ieee80211_vif *vif,
	void (*it)(struct ieee80211_hw *, struct ieee80211_vif *, struct ieee80211_sta *, struct ieee80211_key_conf *, void *), void *d);
#define ieee80211_iter_keys_rcu ieee80211_iter_keys
void ieee80211_tx_status_irqsafe(struct ieee80211_hw *hw, struct sk_buff *skb);
void ieee80211_free_txskb(struct ieee80211_hw *hw, struct sk_buff *skb);
struct sk_buff *ieee80211_tx_dequeue(struct ieee80211_hw *hw, struct ieee80211_txq *txq);
void ieee80211_txq_get_depth(struct ieee80211_txq *txq, unsigned long *frames, unsigned long *bytes);
struct sk_buff *ieee80211_beacon_get_tim(struct ieee80211_hw *hw, struct ieee80211_vif *vif, u16 *tim_off, u16 *tim_len, unsigned link);
struct sk_buff *ieee80211_probereq_get(struct ieee80211_hw *hw, const u8 *src, const u8 *ssid, size_t len, size_t room);
struct sk_buff *ieee80211_proberesp_get(struct ieee80211_hw *hw, struct ieee80211_vif *vif);
struct sk_buff *ieee80211_pspoll_get(struct ieee80211_hw *hw, struct ieee80211_vif *vif);
struct sk_buff *ieee80211_nullfunc_get(struct ieee80211_hw *hw, struct ieee80211_vif *vif, int link, bool qos);
void ieee80211_restart_hw(struct ieee80211_hw *hw);
#define ieee80211_stop_queues(hw) ((void)(hw))
#define ieee80211_wake_queues(hw) ((void)(hw))
#define ieee80211_request_smps(...) ((void)0)
#define ieee80211_start_tx_ba_session(...) (-EOPNOTSUPP)
#define ieee80211_scan_completed(hw, i) ((void)(hw), (void)(i))
#define ieee80211_cqm_rssi_notify(...) ((void)0)
#define ieee80211_connection_loss(v) ((void)(v))
#endif
