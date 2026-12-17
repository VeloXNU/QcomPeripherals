"""Exercise the actual patched ath12k lookup against synthetic RCU snapshots."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
source = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "drivers/Ath12kWifi/out/ath12k-src/dp_peer.c"
with tempfile.TemporaryDirectory() as work:
    patched = Path(work) / "peer.c"
    patch = root / "platform/qcom/ath12k-peer-zero.patch"
    subprocess.run(["patch", "-F", "0", "-o", patched, source],
                   input=patch.read_bytes(), check=True)
    code = patched.read_text()
    start = code.index("struct ath12k_dp_peer *ath12k_dp_peer_find_by_peerid(")
    end = code.index("EXPORT_SYMBOL", start)
    test = r"""
#include <assert.h>
#include <stddef.h>
typedef unsigned short u16;
typedef unsigned char u8;
#define ATH12K_GROUP_MAX_RADIO 2
#define ATH12K_NUM_MAX_LINKS 2
#define ATH12K_DP_PEER_ID_INVALID 8
#define RCU_LOCKDEP_WARN(...)
#define rcu_dereference(p) (p)
struct ath12k_dp_link_peer {int peer_id,hw_link_id; void *sta;};
struct ath12k_dp_peer {int is_mlo,peer_id; void *sta; u8 hw_links[2]; struct ath12k_dp_link_peer *link_peers[2];};
struct ath12k_dp {int base;};
struct table {struct ath12k_dp_peer *dp_peers[16];};
struct ath12k_pdev_dp {struct ath12k_dp *dp; struct table *dp_hw; u8 hw_link_id;};
static u16 ath12k_dp_peer_get_peerid_index(struct ath12k_dp *dp,u16 id){return dp->base+id;}
""" + code[start:end] + r"""
#define get(i) ath12k_dp_peer_find_by_peerid(&p,i)
int main(void) {
    struct table t={0};
    struct ath12k_dp dp={8};
    struct ath12k_pdev_dp p={&dp,&t,0};
    struct ath12k_dp_link_peer l={0,0,&t};
    struct ath12k_dp_peer a={0,0,&t,{1,0},{NULL,&l}};
    t.dp_peers[0]=&a;
    assert(!get(0) && !get(8));
    t.dp_peers[8]=&a;
    assert(get(0)==&a);
    p.hw_link_id=1; assert(!get(0));
    p.hw_link_id=2; assert(!get(0)); p.hw_link_id=0;
    a.hw_links[0]=2; assert(!get(0)); a.hw_links[0]=1;
    a.is_mlo=1; assert(!get(0)); a.is_mlo=0;
    l.sta=&dp; assert(!get(0)); l.sta=&t;
    l.peer_id=1; assert(!get(0)); l.peer_id=0;
    a.peer_id=1; assert(!get(0)); a.peer_id=0;
    a.link_peers[1]=NULL; assert(!get(0));
    t.dp_peers[8]=NULL; assert(!get(0));
    t.dp_peers[9]=&a; assert(get(1)==&a);
    a.link_peers[1]=&l; t.dp_peers[8]=&a; assert(get(0)==&a);
}
"""
    exe = Path(work) / "test"
    subprocess.run(["cc","-std=c11","-Wall","-Werror","-x","c","-","-o",exe],
                   input=test, text=True, check=True)
    subprocess.run([exe], check=True)
