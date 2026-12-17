/* Settings selects networks; upstream wpa_supplicant owns the connection SME. */
#include "utils/includes.h"
#include "utils/common.h"
#include <limits.h>
#include "config.h"
#include "wpa_supplicant_i.h"
#include "ctrl_iface.h"
#include "nw_supplicant_frontend.h"

extern void nw_qcom_report_auth_failure(void *priv);
extern void nw_qcom_report_request_failure(void *priv, unsigned operation, int status);

static int command(struct wpa_supplicant *supplicant, char *text, int network_id)
{
  size_t length = 0;
  char *reply = wpa_supplicant_ctrl_iface_process(supplicant, text, &length);
  int result = -1;
  if (reply) {
    if (network_id) {
      char *end;
      long id = strtol(reply, &end, 10);
      if (end != reply && end <= reply + length && id >= 0 && id <= INT_MAX) result = id;
    } else if (length >= 2 && os_memcmp(reply, "OK", 2) == 0) {
      result = 0;
    }
    os_free(reply);
  } else if (!network_id && length == 2) {
    result = 0;
  }
  return result;
}
static int fixed_command(struct wpa_supplicant *supplicant, const char *text)
{
  char buffer[64];
  if (os_strlcpy(buffer, text, sizeof(buffer)) >= sizeof(buffer)) return -1;
  return command(supplicant, buffer, 0);
}
static int join(struct wpa_supplicant *supplicant, const struct nw_control_view *event)
{
  size_t ssid_length, password_length;
  const u8 *ssid = nw_control_get(event, NW_CONTROL_ATTR_SSID, &ssid_length);
  const u8 *password = nw_control_get(event, NW_CONTROL_ATTR_PASSWORD, &password_length);
  size_t bssid_length;
  const u8 *bssid = nw_control_get(event, NW_CONTROL_ATTR_BSSID, &bssid_length);
  if (!ssid || !ssid_length || ssid_length > 32 || password_length > 64 ||
      (password_length && password_length < 8) ||
      (bssid && (bssid_length != ETH_ALEN || is_zero_ether_addr(bssid) || is_multicast_ether_addr(bssid)))) return -1;
  if (password_length && password_length < 64 && has_ctrl_char(password, password_length)) return -1;
  if (password_length == 64) {
    u8 psk[32];
    int invalid = hexstr2bin((const char *)password, psk, sizeof(psk));
    forced_memzero(psk, sizeof(psk));
    if (invalid) return -1;
  }
  /* wifid retains saved networks. The supplicant holds only its active profile
   * in RAM; REMOVE_NETWORK also clears old SME, PMK and handshake ownership. */
  if (fixed_command(supplicant, "REMOVE_NETWORK all")) return -1;
  char text[512] = "ADD_NETWORK";
  int id = command(supplicant, text, 1);
  if (id < 0) return -1;
  char ssid_hex[65]; wpa_snprintf_hex(ssid_hex, sizeof(ssid_hex), ssid, ssid_length);
  os_snprintf(text, sizeof(text), "SET_NETWORK %d ssid %s", id, ssid_hex);
  if (command(supplicant, text, 0)) goto fail;
  if (bssid) {
    os_snprintf(text, sizeof(text), "SET_NETWORK %d bssid " MACSTR, id, MAC2STR(bssid));
    if (command(supplicant, text, 0)) goto fail;
  }
  os_snprintf(text, sizeof(text), "SET_NETWORK %d key_mgmt %s", id,
              password_length ? "WPA-PSK WPA-PSK-SHA256" : "NONE");
  if (command(supplicant, text, 0)) goto fail;
  if (password_length) {
    /* wpa_config_parse_psk takes the literal bytes up to the last quote.
     * printf_encode would change quotes, backslashes and non-ASCII bytes. */
    const char *quote = password_length == 64 ? "" : "\"";
    os_snprintf(text, sizeof(text), "SET_NETWORK %d psk %s%.*s%s", id, quote,
                (int)password_length, (const char *)password, quote);
    int result = command(supplicant, text, 0);
    forced_memzero(text, sizeof(text));
    if (result) goto fail;
    os_snprintf(text, sizeof(text), "SET_NETWORK %d proto RSN", id);
    if (command(supplicant, text, 0)) goto fail;
    os_snprintf(text, sizeof(text), "SET_NETWORK %d ieee80211w 1", id);
    if (command(supplicant, text, 0)) goto fail;
  }
  os_snprintf(text, sizeof(text), "SET_NETWORK %d scan_ssid 1", id);
  if (command(supplicant, text, 0)) goto fail;
  os_snprintf(text, sizeof(text), "SELECT_NETWORK %d", id);
  if (!command(supplicant, text, 0)) return 0;
fail:
  forced_memzero(text, sizeof(text));
  os_snprintf(text, sizeof(text), "REMOVE_NETWORK %d", id);
  command(supplicant, text, 0);
  return -1;
}
int nw_supplicant_request(void *context, const struct nw_control_view *event)
{
  struct wpa_supplicant *supplicant = context;
  int result = -1;
  switch (event->header.operation) {
  case NW_CONTROL_JOIN_REQUEST: result = join(supplicant, event); break;
  case NW_CONTROL_DISCONNECT_REQUEST: result = fixed_command(supplicant, "DISCONNECT"); break;
  case NW_CONTROL_SCAN_REQUEST: {
    size_t length; const u8 *ssid = nw_control_get(event, NW_CONTROL_ATTR_SSID, &length);
    size_t packed_size;
    const u8 *packed = nw_control_get(event, NW_CONTROL_ATTR_SCAN_SSIDS, &packed_size);
    if (packed) {
      size_t n = packed_size / 33;
      if (ssid || packed_size % 33 || !n || n > NW_CONTROL_SCAN_NAMES_MAX ||
          n > (size_t)supplicant->max_scan_ssids) break;
      char text[5 + NW_CONTROL_SCAN_NAMES_MAX * 70] = "SCAN";
      size_t used = 4;
      for (size_t i = 0; i < n; ++i) {
        const u8 *entry = packed + 33 * i;
        if (!entry[0] || entry[0] > 32) { used = 0; break; }
        os_memcpy(text + used, " ssid ", 6);
        used += 6;
        wpa_snprintf_hex(text + used, sizeof(text) - used, entry + 1, entry[0]);
        used += 2 * entry[0];
      }
      if (used) result = command(supplicant, text, 0);
    } else if (ssid && length && length <= 32) {
      char hex[65], text[80]; wpa_snprintf_hex(hex, sizeof(hex), ssid, length);
      os_snprintf(text, sizeof(text), "SCAN ssid %s", hex); result = command(supplicant, text, 0);
    } else result = fixed_command(supplicant, "SCAN");
    /* The channels the UI asked for (at most 32, as the kernel limits them): a scan of every band takes about 16 s on WCN7850,
     * longer than the UI waits for it. "SCAN freq=" maps the list through the driver's channel table, which this driver does not
     * report, so the list goes to the manual scan the command just queued (it starts from the event loop, after this returns).
     * A malformed list scans every band. */
    size_t bytes; const u8 *frequencies = nw_control_get(event, NW_CONTROL_ATTR_SCAN_FREQUENCIES, &bytes);
    if (!result && frequencies && bytes && bytes % 4 == 0 && bytes / 4 <= 32 && supplicant->scan_req == MANUAL_SCAN_REQ) {
      int *list = os_calloc(bytes / 4 + 1, sizeof(int));
      if (list) {
        for (size_t i = 0; i < bytes / 4; i++) list[i] = (int)WPA_GET_LE32(frequencies + i * 4);
        os_free(supplicant->manual_scan_freqs); supplicant->manual_scan_freqs = list;
      }
    }
    break;
  }
  case NW_CONTROL_POWER_REQUEST: {
    uint32_t state;
    if (!nw_control_get_u32(event, NW_CONTROL_ATTR_OPERSTATE, &state))
      // Radio power does not select a network. Settings/wifid owns selection.
      result = fixed_command(supplicant, "DISCONNECT");
    break;
  }
  }
  if (result && event->header.operation == NW_CONTROL_JOIN_REQUEST)
    nw_qcom_report_request_failure(supplicant->drv_priv, event->header.operation, NW_CONTROL_INVALID);
  if (result && event->header.operation == NW_CONTROL_SCAN_REQUEST)
    nw_qcom_report_request_failure(supplicant->drv_priv, event->header.operation, NW_CONTROL_BUSY);
  return result;
}
void nw_supplicant_auth_failed(void *context, const char *reason)
{
  struct wpa_supplicant *supplicant = context;
  if (supplicant->driver && !os_strcmp(supplicant->driver->name, "qcom") &&
      (!os_strcmp(reason, "WRONG_KEY") || !os_strcmp(reason, "NO_PSK_AVAILABLE")))
    nw_qcom_report_auth_failure(supplicant->drv_priv);
}
