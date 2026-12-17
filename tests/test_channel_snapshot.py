"""Exercise the production channel snapshot with synthetic cfg80211 bands."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / "drivers/Ath12kWifi/src/nw_mainline.c").read_text()
snapshot = src[src.index("static u16 channel_mhz"):src.index("static void scan_snapshot(")]
code = r"""
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>
typedef uint16_t u16;
#define ARRAY_SIZE(a) (sizeof(a) / sizeof(*(a)))
#define NUM_NL80211_BANDS 4
#define IEEE80211_CHAN_DISABLED 1
#define IEEE80211_CHAN_NO_20MHZ 2
struct ieee80211_channel { unsigned flags, center_freq; };
struct ieee80211_supported_band { int n_channels; struct ieee80211_channel *channels; };
struct wiphy { struct ieee80211_supported_band *bands[4]; };
static int boundary_lock;
static void lx_shared_spin_lock(int *p) { assert(!*p); *p=1; }
static void lx_shared_spin_unlock(int *p) { assert(*p); *p=0; }
""" + snapshot + r"""
int main(void) {
  u16 out[4] = {0};
  struct ieee80211_channel channels[257]={{0,2412},{1,2417},{2,2422},{0,5765}};
  struct ieee80211_supported_band low={3,channels}, high={1,channels+3};
  struct wiphy radio={{&low,NULL,&high,NULL}};
  assert(nw_wifi_channels(out,4)==-EAGAIN);
  snapshot_channels(&radio);
  assert(nw_wifi_channels(NULL,4)==-EINVAL);
  assert(nw_wifi_channels(out,1)==-ENOSPC && !out[0]);
  assert(nw_wifi_channels(out,4)==2 && out[0]==2412 && out[1]==5765);
  channels[0].flags=1;
  assert(nw_wifi_channels(out,4)==2);
  snapshot_channels(&radio);
  assert(nw_wifi_channels(out,4)==1 && out[0]==5765);
  radio.bands[2]=NULL;
  snapshot_channels(&radio);
  assert(nw_wifi_channels(out,4)==0);
  memset(channels,0,sizeof channels);
  low.n_channels=257;
  snapshot_channels(&radio);
  assert(nw_wifi_channels(out,4)==-ENOSPC && !boundary_lock);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "channels"
    subprocess.run(["cc","-std=c11","-Wall","-Werror","-x","c","-","-o",exe],
                   input=code,text=True,check=True)
    subprocess.run([exe],check=True)
