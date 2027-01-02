"""Host regression checks: build isolation and real radio init against a fake IDF."""
import importlib.util
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

HERE = Path(__file__).resolve().parents[1]
ROOT = HERE.parents[1]
spec = importlib.util.spec_from_file_location("e1002_build", HERE / "build.py")
build = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build)


def patched_source(project, relative):
    """Exercise committed patches without changing the third_party worktree."""
    pristine = subprocess.check_output(
        ["git", "-C", str(ROOT / "third_party" / project), "show", f"HEAD:{relative}"]
    )
    with tempfile.TemporaryDirectory() as tmp:
        target = Path(tmp) / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(pristine)
        patch_dir = ROOT / "patches" / project
        for name in (patch_dir / "series").read_text().splitlines():
            if name and not name.startswith("#"):
                subprocess.run(["git", "apply", f"--include={relative}",
                                str(patch_dir / name)], cwd=tmp, check=True)
        return target.read_text()


class Variants(unittest.TestCase):
    def test_isolated_config_and_common_defaults(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(build, "run") as run:
            # build.py resolves build_dir; on macOS /var/folders → /private/var/folders.
            out_root = Path(tmp).resolve()
            for name in build.IDF_VARIANTS:
                build.build_variant(name, tmp)
            commands = [call.args[0] for call in run.call_args_list]
            for name, cmd in zip(build.IDF_VARIANTS, commands):
                self.assertIn(f"SDKCONFIG={out_root}/e1002-{name}/sdkconfig", cmd)
                defaults = next(v for v in cmd if str(v).startswith("SDKCONFIG_DEFAULTS="))
                self.assertIn("sdkconfig.airdrop;", defaults)
                self.assertTrue(defaults.endswith(build.IDF_VARIANTS[name]))

    def test_open_cargo_command_targets_foa_tree(self):
        with tempfile.TemporaryDirectory() as tmp:
            cmd = build.open_cargo_cmd(tmp)
            self.assertEqual(cmd[0], "cargo")
            self.assertIn("--release", cmd)
            self.assertTrue(any("esp32s3" in str(c) for c in cmd))
            self.assertTrue(any("firmware" in str(c) for c in cmd))
            self.assertEqual(build.OPEN_TARGET, "xtensa-esp32s3-none-elf")
            self.assertIn(build.OPEN_TARGET, cmd)
            out = Path(tmp).resolve() / "e1002-open" / "cargo-target"
            self.assertIn(str(out), cmd)
            self.assertTrue((build.OPEN_DIR / "Cargo.toml").is_file())
            self.assertTrue((build.OPEN_DIR / "src" / "main.rs").is_file())
            main = (build.OPEN_DIR / "src" / "main.rs").read_text()
            self.assertIn("foa_sta", main)
            self.assertIn("foa_awdl", main)
            self.assertIn("AWDL_CHANNEL", main)
            # Not a heartbeat-only stub: real association/scan + companion UART TX.
            self.assertIn("connect_by_ssid", main)
            self.assertIn("scan_continuously", main)
            self.assertIn("companion_uart_task", main)
            self.assertIn("AwdlEvent", main)

    def test_radio_ownership_and_channel_guard(self):
        source = patched_source("ESP32Drop", "ESP32Drop/src/awdl/port/awdl_port_esp32.cpp")
        start = source.index("static esp_err_t wifi_probe_init(void) {")
        end = source.index("\n}\n", start) + 2
        function = source[start:end]
        stub = r'''
#include <cassert>
#include <cstring>
#include <vector>
#include <string>
using esp_err_t = int;
using wifi_mode_t = int;
constexpr int ESP_OK=0, ESP_ERR_INVALID_STATE=1, WIFI_MODE_STA=1, WIFI_MODE_AP=2,
 WIFI_MODE_APSTA=3, WIFI_IF_AP=1, WIFI_AUTH_OPEN=0, WIFI_STORAGE_RAM=0,
 WIFI_PS_NONE=0, WIFI_PROMIS_FILTER_MASK_MGMT=1, WIFI_PROMIS_FILTER_MASK_DATA=2,
 WIFI_SECOND_CHAN_NONE=0, PROBE_CHANNEL=6;
struct wifi_ap_record_t { int primary=6; };
struct wifi_init_config_t {};
#define WIFI_INIT_CONFIG_DEFAULT() wifi_init_config_t{}
struct wifi_config_t { struct { unsigned char ssid[33]; int channel, authmode,
 ssid_hidden, max_connection, beacon_interval; } ap; };
struct wifi_promiscuous_filter_t { int filter_mask; };
unsigned char g_awdl_mac[6];
int channel=6, mode=WIFI_MODE_STA, fail=0;
std::vector<std::string> calls;
int record(const char *s) { calls.push_back(s); return fail == (int)calls.size() ? 42 : 0; }
void ignore_state(int) {}
#define SIMPLE(name) template<class... T> int name(T...){return record(#name);}
SIMPLE(nvs_flash_init) SIMPLE(esp_netif_init) SIMPLE(esp_event_loop_create_default)
SIMPLE(esp_wifi_init) SIMPLE(esp_wifi_set_storage) SIMPLE(esp_wifi_set_mac)
SIMPLE(esp_wifi_set_config) SIMPLE(esp_wifi_start) SIMPLE(esp_wifi_register_80211_tx_cb)
SIMPLE(esp_wifi_set_ps) SIMPLE(esp_wifi_set_promiscuous_filter)
SIMPLE(esp_wifi_set_promiscuous_rx_cb) SIMPLE(esp_wifi_set_promiscuous)
SIMPLE(esp_wifi_set_channel)
int esp_wifi_get_mode(int *out) {*out=mode; return record("get_mode");}
int esp_wifi_sta_get_ap_info(wifi_ap_record_t *out) {out->primary=channel; return record("get_ap");}
int esp_wifi_set_mode(int m) {mode=m; return record("set_mode");}
int esp_wifi_get_mac(int, unsigned char *out) {memset(out, 0x10, 6); return record("get_mac");}
void raw_tx_done_cb() {} void sniffer_cb() {}
bool called(const char *s) {for(auto &c:calls) if(c==s)return true; return false;}
'''
        assertions = r'''
int main() {
 assert(wifi_probe_init()==ESP_OK);
 const int successful_calls = calls.size();
#if CONFIG_AIRDROP_COEX
 assert(mode==WIFI_MODE_APSTA);
 assert(!called("esp_wifi_init") && !called("esp_wifi_start"));
 assert(!called("esp_wifi_set_channel") && !called("esp_wifi_set_mac"));
 mode=WIFI_MODE_STA; channel=11; calls.clear();
 assert(wifi_probe_init()==ESP_ERR_INVALID_STATE); assert(mode==WIFI_MODE_STA);
 mode=WIFI_MODE_AP; channel=6; calls.clear();
 assert(wifi_probe_init()==ESP_ERR_INVALID_STATE); assert(mode==WIFI_MODE_AP);
#else
 assert(mode==WIFI_MODE_AP); assert(called("esp_wifi_init"));
 assert(called("esp_wifi_start") && called("esp_wifi_set_channel"));
 assert((g_awdl_mac[0] & 3)==2);
#endif
 // Every fallible driver API after the three shared init calls propagates errors.
 for (int n=4; n<=successful_calls; ++n) {
   calls.clear(); mode=WIFI_MODE_STA; channel=6; fail=n;
   assert(wifi_probe_init()==42);
 }
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            cpp = Path(tmp) / "probe.cpp"
            cpp.write_text(stub + function + assertions)
            for coex in (0, 1):
                binary = Path(tmp) / f"probe-{coex}"
                subprocess.run(["g++", "-std=c++17", f"-DCONFIG_AIRDROP_COEX={coex}", str(cpp), "-o", str(binary)], check=True)
                subprocess.run([str(binary)], check=True)


    def test_listener_shutdown_keeps_interface_while_busy(self):
        source = patched_source("ESP32Drop", "ESP32Drop/src/airdrop/port/ad_port_esp32.cpp")
        start = source.index("int ad_end(void) {")
        end = source.index("\n}\n", start) + 2
        stub = r'''
#include <cassert>
#include <cstddef>
#define pdMS_TO_TICKS(x) (x)
bool g_listener_stop=false, g_listener_running=false, detached=false;
int remaining=0;
void *g_arch_block=nullptr; const unsigned char *g_arch_buf=nullptr;
unsigned g_arch_len=0; bool g_arch_ready=false, g_rx_active=false; int freed=0;
void heap_caps_free(void *p) { if (p) freed++; }
void vTaskDelay(int) { if(remaining>0 && --remaining==0) g_listener_running=false; }
void awdl_rx_tap_set(std::nullptr_t, std::nullptr_t) {detached=true;}
'''
        assertions = r'''
int main() {
 static char block[4];
 g_listener_running=true; g_arch_block=block; g_arch_ready=true;
 assert(ad_end()==-1); assert(g_listener_stop); assert(!detached);
 assert(g_arch_ready && freed==0);   // busy: nothing released
 remaining=3;
 assert(ad_end()==0); assert(detached); assert(!g_listener_running);
 // A re-attach must not inherit an uncollected archive.
 assert(!g_arch_ready && !g_arch_block && freed==1);
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            cpp = Path(tmp) / "stop.cpp"
            cpp.write_text(stub + source[start:end] + assertions)
            binary = Path(tmp) / "stop"
            subprocess.run(["g++", "-std=c++17", str(cpp), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


    def test_web_ui_refused_over_awdl_only_in_coex(self):
        source = patched_source("esp32-photoframe", "main/http_server.c")
        start = source.index("#if CONFIG_AIRDROP_COEX\n// httpd listens on every interface")
        end = source.index("\n}\n", source.index("static esp_err_t auth_gate(httpd_req_t *req)\n{")) + 2
        stub = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdint>
using esp_err_t=int; using socklen_t=unsigned;
constexpr int ESP_OK=0, HTTP_GET=0, HTTP_POST=1, AF_INET=2, AF_INET6=10;
struct httpd_req_t {int method; const char *uri; void *user_ctx;};
struct sockaddr {int sa_family;};
struct in6_addr {uint8_t b[16];};
struct sockaddr_in6 {int sin6_family; in6_addr sin6_addr;};
struct sockaddr_storage {int ss_family; uint8_t pad[32];};
using http_handler_fn=int(*)(httpd_req_t*);
enum auth_result_t {AUTH_OK, AUTH_DENIED, AUTH_LOCKED_OUT};
auth_result_t result=AUTH_OK;
bool handled=false, via_awdl=false; int family=AF_INET6;
const char *status=nullptr;
int httpd_req_to_sockfd(httpd_req_t*) {return 3;}
int getsockname(int, sockaddr *s, socklen_t*) {
 auto *a=(sockaddr_in6*)s; a->sin6_family=family; memset(&a->sin6_addr, via_awdl?0xfe:0x20, 16); return 0;}
bool airdrop_bridge_is_awdl_addr(const uint8_t ip6[16]) {return ip6[0]==0xfe;}
bool refuse_foreign_request(httpd_req_t*) {return false;}
auth_result_t http_auth_check(httpd_req_t*, int64_t*) {return result;}
void httpd_resp_set_status(httpd_req_t*, const char *s) {status=s;}
void httpd_resp_set_hdr(httpd_req_t*, const char*, const char*) {}
void httpd_resp_set_type(httpd_req_t*, const char*) {}
int httpd_resp_sendstr(httpd_req_t*, const char*) {return 0;}
int handler(httpd_req_t*) {handled=true; return 0;}
'''
        assertions = r'''
int main() {
 httpd_req_t req{HTTP_GET, "/", (void*)handler};
 auth_gate(&req); assert(handled);                   // Wi-Fi client
 handled=false; via_awdl=true; auth_gate(&req);
#if CONFIG_AIRDROP_COEX
 assert(!handled && !strcmp(status,"403 Forbidden"));
#else
 assert(handled);
#endif
 handled=false; via_awdl=false; req.method=HTTP_POST; auth_gate(&req);
 assert(handled);                                    // writes stay open on Wi-Fi
 handled=false; family=AF_INET; via_awdl=true; auth_gate(&req); assert(handled);
 handled=false; family=AF_INET6; via_awdl=false; result=AUTH_DENIED;
 auth_gate(&req); assert(!handled && !strcmp(status,"401 Unauthorized"));
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            cpp = Path(tmp) / "http.cpp"
            cpp.write_text(stub + source[start:end] + assertions)
            for coex in (0, 1):
                binary = Path(tmp) / f"http-{coex}"
                subprocess.run(["g++", "-std=c++17", f"-DCONFIG_AIRDROP_COEX={coex}",
                                str(cpp), "-o", str(binary)], check=True)
                subprocess.run([str(binary)], check=True)

    def test_main_firmware_defaults_to_concurrent(self):
        self.assertEqual(build.resolve_variant("main"), "coex")
        self.assertEqual(build.resolve_variant("airdrop"), "switch")
        kconfig = (ROOT / "components/airdrop_bridge/Kconfig").read_text()
        self.assertIn("default y", kconfig)
        self.assertIn("# CONFIG_AIRDROP_COEX is not set",
                      (HERE / "sdkconfig.switch").read_text())
        airdrop_cfg = (HERE / "sdkconfig.airdrop").read_text()
        self.assertIn("CONFIG_LWIP_MAX_SOCKETS=32", airdrop_cfg)
        self.assertNotIn("CONFIG_MBEDTLS_INTERNAL_MEM_ALLOC=y", airdrop_cfg)
        main = patched_source("esp32-photoframe", "main/main.c")
        self.assertIn("airdrop_bridge_start_coex(", main)
        http = patched_source("esp32-photoframe", "main/http_server.c")
        self.assertIn('register_uri("/api/airdrop", HTTP_GET, airdrop_handler)', http)
        prov_c = patched_source("esp32-photoframe", "main/wifi_provisioning.c")
        self.assertIn('"airdrop_coex_channel"', prov_c)
        self.assertIn('"channel"', prov_c)
        prov_vue = patched_source("esp32-photoframe", "webapp/src/views/ProvisionPage.vue")
        self.assertIn("airdrop_coex_channel", prov_vue)
        self.assertIn("20 MHz", prov_vue)
        picker_vue = patched_source("esp32-photoframe", "webapp/src/components/WifiNetworkPicker.vue")
        self.assertIn("ch ${n.channel}", picker_vue)
        power = patched_source("esp32-photoframe", "main/power_manager.c")
        self.assertLess(power.index("airdrop_bridge_stop();"),
                        power.index("display_prepare_for_sleep("))

    def test_ruview_preserves_existing_promiscuous_owner(self):
        source = patched_source("RuView", "firmware/esp32-csi-node/main/csi_collector.c")
        # Extract the promiscuous ownership block from csi_collector_init() and
        # the full csi_collector_stop() to verify AWDL's promiscuous RX callback
        # and filter are never clobbered when RuView starts or stops.
        p_start = source.index("    bool already_promisc = false;")
        p_end = source.index("\n#if CONFIG_SOC_WIFI_HE_SUPPORT", p_start)
        promisc_block = source[p_start:p_end]
        s_start = source.index("void csi_collector_stop(void)")
        s_end = source.index("\n}\n", s_start) + 2
        stop_fn = source[s_start:s_end]
        stub = r'''
#include <cassert>
#include <cstddef>
#include <cstdint>
#define ESP_OK 0
#define ESP_ERROR_CHECK(x) assert((x) == ESP_OK)
#define ESP_LOGI(...) ((void)0)
#define WIFI_PROMIS_FILTER_MASK_MGMT 1
struct wifi_promiscuous_filter_t { int filter_mask; };
using esp_ping_handle_t = void*;
esp_ping_handle_t s_self_ping = nullptr;
bool s_owns_promisc = false;
int64_t s_next_edge_enqueue_us = 0, s_last_process_us = 0;
uint64_t s_last_gate_bucket = 0;
bool g_promisc = false;
int g_set_promisc_calls = 0, g_set_cb_calls = 0, g_set_filt_calls = 0;
int esp_wifi_get_promiscuous(bool *en) { *en = g_promisc; return ESP_OK; }
int esp_wifi_set_promiscuous(bool en) { g_promisc = en; g_set_promisc_calls++; return ESP_OK; }
int esp_wifi_set_promiscuous_rx_cb(void (*)(void*, int)) { g_set_cb_calls++; return ESP_OK; }
int esp_wifi_set_promiscuous_filter(const wifi_promiscuous_filter_t *) { g_set_filt_calls++; return ESP_OK; }
void wifi_promiscuous_cb(void*, int) {}
void esp_ping_stop(esp_ping_handle_t) {}
void esp_ping_delete_session(esp_ping_handle_t) {}
void esp_wifi_set_csi(bool) {}
void esp_wifi_set_csi_rx_cb(void*, void*) {}
void init_promisc_portion() {
'''
        assertions = r'''
int main() {
  // Case 1: AWDL already owns promiscuous mode -> RuView must leave it alone.
  g_promisc = true;
  init_promisc_portion();
  assert(!s_owns_promisc);
  assert(g_set_promisc_calls == 0 && g_set_cb_calls == 0 && g_set_filt_calls == 0);
  csi_collector_stop();
  assert(g_promisc);
  assert(g_set_promisc_calls == 0);

  // Case 2: Nobody owns promiscuous mode -> RuView claims and releases it.
  g_promisc = false;
  init_promisc_portion();
  assert(s_owns_promisc && g_promisc);
  assert(g_set_promisc_calls == 1 && g_set_cb_calls == 1 && g_set_filt_calls == 1);
  csi_collector_stop();
  assert(!s_owns_promisc && !g_promisc);
  assert(g_set_promisc_calls == 2);
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            cpp = Path(tmp) / "ruview_promisc.cpp"
            cpp.write_text(stub + promisc_block + "\n}\n" + stop_fn + assertions)
            binary = Path(tmp) / "ruview_promisc"
            subprocess.run(["g++", "-std=c++17", str(cpp), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


    def test_ota_targets_mio_embedded_and_parses_release_array(self):
        cfg = patched_source("esp32-photoframe", "main/config.h")
        self.assertIn(
            "https://api.github.com/repos/mio-aotearoa/mio-embedded/releases?per_page=10",
            cfg,
        )
        self.assertNotIn("aitjcize/esp32-photoframe", cfg)
        policy_h = patched_source("esp32-photoframe", "main/ota_policy.h")
        self.assertIn("https://mio-aotearoa.github.io/mio-embedded/", policy_h)
        self.assertNotIn("aitjcize.github.io", policy_h)
        ota_vue = patched_source("esp32-photoframe", "webapp/src/components/OtaUpdate.vue")
        self.assertIn("https://github.com/mio-aotearoa/mio-embedded/releases", ota_vue)
        self.assertNotIn("aitjcize/esp32-photoframe/releases", ota_vue)

        with tempfile.TemporaryDirectory() as tmp, patch.object(build, "run") as run:
            build.build_variant("coex", tmp, version="v2027.0102.0934")
            cmd = run.call_args_list[0].args[0]
            self.assertIn("FIRMWARE_VERSION=v2027.0102.0934", cmd)
            self.assertIn("PROJECT_VER=v2027.0102.0934", cmd)

        # Compile and run the real patched ota_release_parse() against a minimal
        # cJSON stub to verify monorepo array parsing and e1002- prefix stripping.
        policy_c = patched_source("esp32-photoframe", "main/ota_policy.c")
        start = policy_c.index("static bool parse_one_release(")
        end = policy_c.index("\nstatic bool dev_manifest_version(", start)
        stub = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
struct cJSON {
  enum Kind { OBJ, ARR, STR, BOOL } kind;
  std::string key, str;
  bool bval = false;
  cJSON *child = nullptr, *next = nullptr;
};
bool cJSON_IsObject(const cJSON *j) { return j && j->kind == cJSON::OBJ; }
bool cJSON_IsArray(const cJSON *j) { return j && j->kind == cJSON::ARR; }
bool cJSON_IsString(const cJSON *j) { return j && j->kind == cJSON::STR; }
bool cJSON_IsTrue(const cJSON *j) { return j && j->kind == cJSON::BOOL && j->bval; }
const char *TAG = "ota";
#define valuestring str.c_str()
const cJSON *cJSON_GetObjectItem(const cJSON *o, const char *k) {
  for (cJSON *c = o ? o->child : nullptr; c; c = c->next)
    if (c->key == k) return c;
  return nullptr;
}
#define cJSON_ArrayForEach(el, arr) for (el = (arr) ? (arr)->child : nullptr; el; el = el->next)
cJSON *g_root = nullptr;
cJSON *cJSON_Parse(const char *) { return g_root; }
void cJSON_Delete(cJSON *) {}
'''
        assertions = r'''
int main() {
  // Build [ {tag: "assets", assets: [dict_pinyin.dat]},
  //         {tag: "e1002-v0.1.99", draft: true, assets: [e1002.bin]},
  //         {tag: "e1002-v0.1.42", assets: [e1002.bin]} ]
  cJSON a1_name{cJSON::STR, "name", "dict_pinyin.dat"};
  cJSON a1_url{cJSON::STR, "browser_download_url", "https://example.com/dict_pinyin.dat"};
  a1_name.next = &a1_url;
  cJSON a1{cJSON::OBJ, "", "", false, &a1_name};
  cJSON r1_tag{cJSON::STR, "tag_name", "assets"};
  cJSON r1_assets{cJSON::ARR, "assets", "", false, &a1};
  r1_tag.next = &r1_assets;
  cJSON r1{cJSON::OBJ, "", "", false, &r1_tag};

  cJSON a2_name{cJSON::STR, "name", "esp32-photoframe-seeedstudio_reterminal_e1002.bin"};
  cJSON a2_url{cJSON::STR, "browser_download_url", "https://github.com/mio-aotearoa/mio-embedded/releases/download/e1002-v0.1.99/esp32-photoframe-seeedstudio_reterminal_e1002.bin"};
  a2_name.next = &a2_url;
  cJSON a2{cJSON::OBJ, "", "", false, &a2_name};
  cJSON r2_tag{cJSON::STR, "tag_name", "e1002-v0.1.99"};
  cJSON r2_draft{cJSON::BOOL, "draft", "", true};
  cJSON r2_assets{cJSON::ARR, "assets", "", false, &a2};
  r2_tag.next = &r2_draft; r2_draft.next = &r2_assets;
  cJSON r2{cJSON::OBJ, "", "", false, &r2_tag};

  cJSON a3_name{cJSON::STR, "name", "esp32-photoframe-seeedstudio_reterminal_e1002.bin"};
  cJSON a3_url{cJSON::STR, "browser_download_url", "https://github.com/mio-aotearoa/mio-embedded/releases/download/e1002-v2027.0102.0934/esp32-photoframe-seeedstudio_reterminal_e1002.bin"};
  a3_name.next = &a3_url;
  cJSON a3{cJSON::OBJ, "", "", false, &a3_name};
  cJSON r3_tag{cJSON::STR, "tag_name", "e1002-v2027.0102.0934"};
  cJSON r3_assets{cJSON::ARR, "assets", "", false, &a3};
  r3_tag.next = &r3_assets;
  cJSON r3{cJSON::OBJ, "", "", false, &r3_tag};

  r1.next = &r2; r2.next = &r3;
  cJSON arr{cJSON::ARR, "", "", false, &r1};
  g_root = &arr;

  char ver[32] = {}, url[256] = {};
  assert(ota_release_parse("{}", "seeedstudio_reterminal_e1002", ver, sizeof(ver), url, sizeof(url)));
  assert(strcmp(ver, "v2027.0102.0934") == 0);
  assert(strstr(url, "e1002-v2027.0102.0934/esp32-photoframe-seeedstudio_reterminal_e1002.bin") != nullptr);
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            cpp = Path(tmp) / "ota_parse.cpp"
            cpp.write_text(stub + policy_c[start:end] + assertions)
            binary = Path(tmp) / "ota_parse"
            subprocess.run(["g++", "-std=c++17", str(cpp), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    unittest.main()
