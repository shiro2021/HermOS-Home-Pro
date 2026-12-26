/* HermOS: kernel functions the added drivers use that Genode's emulation lacks (tools/drivers) */
extern void lx_emul_trace_and_stop(char const *func) __attribute__((noreturn));

unsigned _bcd2bin(unsigned char v) { return (v & 0x0f) + (v >> 4) * 10; }

void ieee80211_report_wowlan_wakeup(void);
void ieee80211_report_wowlan_wakeup(void) { lx_emul_trace_and_stop("ieee80211_report_wowlan_wakeup"); }

int pci_set_power_state(void *dev, int state) { (void)dev; (void)state; return 0; }

