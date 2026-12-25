#!/usr/bin/env python3
"""
gen_config.py

Derives the bare-metal FSP configuration used by every project in this
portfolio from Renesas' own EK-RA8D1 quickstart configuration.

Why derive it this way?
    The quickstart project is the one Renesas configuration that is known to
    drive the OV3640 camera, the MIPI LCD, the GT911 touch controller and the
    SDRAM at the same time on a real EK-RA8D1. Its clock tree and display
    timing are therefore taken over unchanged, and its pin table with the few
    edits listed below. Everything that belongs to FreeRTOS, networking,
    crypto, Dave2D and so on is removed.

Input
    configuration.xml of
    ra-fsp-examples/example_projects/ek_ra8d1/_quickstart/quickstart_ek_ra8d1_ep/e2studio
    at git tag v6.3.0.example.1 (FSP 6.3.0)

Usage
    python3 gen_config.py <quickstart configuration.xml> <output configuration.xml>
"""
import sys
import xml.etree.ElementTree as ET

# ---------------------------------------------------------------------------
# What to keep
# ---------------------------------------------------------------------------

# (class, group, subgroup) of the FSP components (pack contents) we need.
KEEP_COMPONENTS = {
    ("BSP", "ra8d1", "device"),
    ("BSP", "ra8d1", "fsp"),
    ("BSP", "ra8d1", "events"),
    ("BSP", "ra8d1", "linker"),
    ("BSP", "Board", "ra8d1_ek"),
    ("CMSIS", "Main", "CoreM"),
    ("Common", "all", "fsp_common"),
    ("HAL Drivers", "all", "r_ceu"),
    ("HAL Drivers", "all", "r_glcdc"),
    ("HAL Drivers", "all", "r_gpt"),
    ("HAL Drivers", "all", "r_icu"),
    ("HAL Drivers", "all", "r_iic_master"),
    ("HAL Drivers", "all", "r_ioport"),
    ("HAL Drivers", "all", "r_mipi_dsi"),
    ("HAL Drivers", "all", "r_mipi_phy"),
    ("HAL Drivers", "all", "r_sci_b_uart"),
}

# Module instances of the quickstart that we keep, found by instance name.
# value = dict of property edits (property id suffix -> new value)
P = "module.driver."
KEEP_MODULES = {
    "g_ioport": {
        "ioport.pincfg": "g_bsp_pin_cfg",
    },
    "g_jlink_console": {
        "uart.name": "g_console_uart",
        "uart.callback": "console_uart_callback",
        "uart.rxi_ipl": "board.icu.common.irq.priority12",
        "uart.txi_ipl": "board.icu.common.irq.priority12",
        "uart.tei_ipl": "board.icu.common.irq.priority12",
        "uart.eri_ipl": "board.icu.common.irq.priority12",
    },
    # User switch S1 is P009 / IRQ13, S2 is P008 / IRQ12. The switches pull
    # the line low when pressed, so a falling edge is a press.
    "g_external_irq10": {
        "external_irq.name": "g_sw1_irq",
        "external_irq.trigger": P + "external_irq.trigger.trig_falling",
        "external_irq.filter_enable": P + "external_irq.filter_enable.true",
        "external_irq.p_callback": "board_button_callback",
        "external_irq.ipl": "board.icu.common.irq.priority10",
    },
    "g_external_irq9": {
        "external_irq.name": "g_sw2_irq",
        "external_irq.trigger": P + "external_irq.trigger.trig_falling",
        "external_irq.filter_enable": P + "external_irq.filter_enable.true",
        "external_irq.p_callback": "board_button_callback",
        "external_irq.ipl": "board.icu.common.irq.priority10",
    },
    # One I2C master (IIC channel 1) is shared by the camera (0x3C) and the
    # touch controller (0x14 or 0x5D). The slave address is set at run time.
    "g_i2c_master1": {
        "i2c_master.name": "g_i2c_bus",
        "i2c_master.slave": "0x3C",
        "i2c_master.p_callback": "i2c_bus_callback",
    },
    # Camera capture: 640 x 480, YCbCr 4:2:2 as a raw byte stream. With all
    # three byte swaps enabled the bytes land in memory in the order they
    # arrive on the bus (Cb, Y0, Cr, Y1), as in Renesas' CEU example.
    "g_ceu": {
        "ceu.name": "g_ceu",
        "ceu.byte_swapping": ",".join([
            P + "ceu.swap_bits.8bit_units",
            P + "ceu.swap_bits.16bit_units",
            P + "ceu.swap_bits.32bit_units"]),
        "ceu.x_pixels": "640",
        "ceu.y_pixels": "480",
        "ceu.x_start_pixel": "0",
        "ceu.y_start_pixel": "0",
        "ceu.p_callback": "camera_ceu_callback",
        "ceu.ipl": "board.icu.common.irq.priority5",
    },
    # 24 MHz master clock for the camera on GTIOC3A (P403).
    "g_cam_clk": {},
    # LCD: one RGB565 layer, 480 x 854, two frame buffers in SDRAM.
    "g_display0": {
        "display.name": "g_display",
        "display.callback": "lcd_glcdc_callback",
        "display.line_detect_ipl": "board.icu.common.irq.priority4",
        "display.input0.buffer_name": "g_lcd_fb",
        "display.input0.buffer_number": "2",
        "display.input0.section": ".sdram_noinit",
        "display.input1.enable": P + "display.input1.enable.false",
        "display.layer1.coordinate.x": "0",
        "display.layer1.coordinate.y": "0",
    },
    "g_mipi_dsi0": {
        "mipi_dsi.name": "g_mipi_dsi0",
        "mipi_dsi.p_callback": "lcd_dsi_callback",
    },
    "g_mipi_phy1": {
        "mipi_phy.name": "g_mipi_phy0",
    },
}

KEEP_DRIVER_CONFIGS = {
    "config.driver.sci_b_uart", "config.driver.iic_master", "config.driver.gpt",
    "config.driver.glcdc", "config.driver.ioport", "config.driver.icu",
    "config.driver.ceu", "config.driver.mipi_dsi",
}

BSP_EDITS = {
    # SDRAM is initialised by R_BSP_SdramInit() from the warm start hook.
    "config.bsp.fsp.sdram.enabled": "config.bsp.fsp.sdram.enabled.enabled",
    # 10 column bits on a 16 bit bus: same value as Renesas' SDRAM example,
    # which tests all 64 MB.
    "config.bsp.fsp.sdram.addr_shift": "config.bsp.fsp.sdram.addr_shift.10",
    "config.bsp.fsp.dcache": "config.bsp.fsp.dcache.enabled",
    "config.bsp.common.main": "0x8000",
    "config.bsp.common.heap": "0x2000",
    "config.bsp.common.checking": "config.bsp.common.checking.enabled",
    "config.bsp.common.early_init": "config.bsp.common.early_init.disabled",
}

# Pin table edits, applied to the quickstart pin set "RA8D1 EK_AI".
PIN_REMOVE_CONFIG_IDS = {
    "ceu.vio_d8", "ceu.vio_d9", "ceu.vio_d10", "ceu.vio_d12",   # CEU runs in 8 bit mode
    "gpt6.gtioc6b", "gpt6.mode", "gpt6.pairing",                 # LED1 becomes a plain GPIO
}
PIN_REMOVE_PINS = {"p704", "p705", "p706", "p415", "p600", "pa01"}
PIN_ADD = [
    # Camera power down (active high) and the second camera control line:
    # driven low exactly as in Renesas' CEU example.
    ("p704", "p704.output.low"), ("p704.gpio_mode", "p704.gpio_mode.gpio_mode_out.low"),
    ("p706", "p706.output.low"), ("p706.gpio_mode", "p706.gpio_mode.gpio_mode_out.low"),
    # LED1 (blue)
    ("p600", "p600.output.low"), ("p600.gpio_mode", "p600.gpio_mode.gpio_mode_out.low"),
    # LCD and touch reset line, released (high) at start-up
    ("pa01", "pa01.output.high"), ("pa01.gpio_mode", "pa01.gpio_mode.gpio_mode_out.high"),
    # I2C lines: open drain with the internal pull-up as a helper
    ("p511.gpio_otype", "p511.gpio_otype.gpio_otype_n_ch_od"),
    ("p511.gpio_pupd", "p511.gpio_pupd.gpio_pupd_ip_up"),
    ("p512.gpio_otype", "p512.gpio_otype.gpio_otype_n_ch_od"),
    ("p512.gpio_pupd", "p512.gpio_pupd.gpio_pupd_ip_up"),
]


# Drive strength of the SDRAM pins. The quickstart leaves the clock and five more SDRAM pins at a lower
# strength in its pin table, because its own SDRAM code (src/sdram.c) configures all SDRAM pins again at
# run time. The projects here call R_BSP_SdramInit(), which does not touch the pins, so the pin table has
# to carry the values. They are the values of Renesas' SDRAM and CEU examples for this board, which use
# R_BSP_SdramInit() too: high for every SDRAM pin and high-speed high for the clock.
SDRAM_DRIVE = "gpio_speed_h"
SDRAM_CLOCK_DRIVE = "gpio_speed_hh"


def fail(msg):
    sys.stderr.write("gen_config: " + msg + "\n")
    sys.exit(1)


def module_name(mod):
    for prop in mod.findall("property"):
        if prop.get("id", "").endswith(".name"):
            return prop.get("value")
    return None


def main(src, dst):
    tree = ET.parse(src)
    root = tree.getroot()

    # ---- general settings ------------------------------------------------
    gs = root.find("generalSettings")
    opts = {o.get("key"): o for o in gs.findall("option")}
    if opts["#FSPVersion#"].get("value") != "6.3.0":
        fail("expected an FSP 6.3.0 source configuration")
    opts["#RTOS#"].set("value", "_none")

    # ---- BSP ---------------------------------------------------------------
    seen = set()
    for cfg in root.find("raBspConfiguration"):
        for prop in cfg.findall("property"):
            if prop.get("id") in BSP_EDITS:
                prop.set("value", BSP_EDITS[prop.get("id")])
                seen.add(prop.get("id"))
    if seen != set(BSP_EDITS):
        fail("BSP properties not found: %s" % sorted(set(BSP_EDITS) - seen))

    # ---- components --------------------------------------------------------
    comps = root.find("raComponentSelection")
    kept = set()
    for comp in list(comps):
        key = (comp.get("class"), comp.get("group"), comp.get("subgroup"))
        if key in KEEP_COMPONENTS:
            kept.add(key)
        else:
            comps.remove(comp)
    if kept != KEEP_COMPONENTS:
        fail("components not found: %s" % sorted(KEEP_COMPONENTS - kept))

    # ---- modules -----------------------------------------------------------
    mc = root.find("raModuleConfiguration")
    keep_ids = set()
    found = set()
    for el in list(mc):
        if el.tag == "module":
            name = module_name(el)
            if name in KEEP_MODULES and name not in found:
                found.add(name)
                keep_ids.add(el.get("id"))
                edits = dict(KEEP_MODULES[name])
                for prop in el.findall("property"):
                    suffix = prop.get("id")[len(P):]
                    if suffix in edits:
                        prop.set("value", edits.pop(suffix))
                if edits:
                    fail("module %s: properties not found: %s" % (name, sorted(edits)))
            else:
                mc.remove(el)
        elif el.tag == "config":
            if el.get("id") not in KEEP_DRIVER_CONFIGS:
                mc.remove(el)
        elif el.tag == "context":
            if el.get("id") != "_hal.0":
                mc.remove(el)
        else:
            mc.remove(el)                      # RTOS objects
    if found != set(KEEP_MODULES):
        fail("modules not found: %s" % sorted(set(KEEP_MODULES) - found))

    def prune(stack_parent):
        for st in list(stack_parent.findall("stack")):
            if st.get("module") in keep_ids:
                prune(st)
            else:
                stack_parent.remove(st)
    hal = [c for c in mc.findall("context") if c.get("id") == "_hal.0"][0]
    prune(hal)
    in_ctx = {st.get("module") for st in hal.iter("stack")}
    if in_ctx != keep_ids:
        fail("stack list mismatch: %s" % sorted(keep_ids ^ in_ctx))

    # ---- pins --------------------------------------------------------------
    pc = root.find("raPinConfiguration")
    ai = None
    for cfg in list(pc.findall("pincfg")):
        nm = cfg.get("name")
        if nm == "RA8D1 EK_AI":
            ai = cfg
        elif nm.endswith(".pincfg"):
            pass                               # the untouched device default set
        else:
            pc.remove(cfg)
    if ai is None:
        fail("pin set RA8D1 EK_AI not found")
    ai.set("name", "RA8D1 EK")
    ai.set("active", "true")
    ai.set("selected", "true")
    ai.set("symbol", "g_bsp_pin_cfg")
    removed = set()
    for st in list(ai.findall("configSetting")):
        cid = st.get("configurationId")
        if cid in PIN_REMOVE_CONFIG_IDS or cid.split(".")[0] in PIN_REMOVE_PINS:
            removed.add(cid)
            ai.remove(st)
    missing = PIN_REMOVE_CONFIG_IDS - removed
    if missing:
        fail("pin settings not found: %s" % sorted(missing))
    present = {st.get("configurationId") for st in ai.findall("configSetting")}
    last = ai.findall("configSetting")[-1]
    for cid, alt in PIN_ADD:
        if cid in present:
            fail("pin setting already present: " + cid)
        el = ET.SubElement(ai, "configSetting", {"altId": alt, "configurationId": cid})
        el.tail = last.tail
    # SDRAM pins: see SDRAM_DRIVE above
    by_id = {st.get("configurationId"): st for st in ai.findall("configSetting")}
    sdram_pins = 0
    sdram_changed = []
    clock_seen = False
    for pin, st in sorted(by_id.items()):
        function = st.get("altId")
        if "." in pin or ".sdram." not in function:
            continue
        is_clock = function.endswith(".sdram.sdclk")
        clock_seen = clock_seen or is_clock
        want = "%s.gpio_speed.%s" % (pin, SDRAM_CLOCK_DRIVE if is_clock else SDRAM_DRIVE)
        drive = by_id.get(pin + ".gpio_drivecapacity")
        if drive is None:
            drive = ET.SubElement(ai, "configSetting", {"altId": want, "configurationId": pin + ".gpio_drivecapacity"})
            sdram_changed.append(pin)
        elif drive.get("altId") != want:
            drive.set("altId", want)
            sdram_changed.append(pin)
        sdram_pins += 1
    if sdram_pins == 0 or not clock_seen:
        fail("SDRAM pins not found in the pin set")
    print("gen_config: %d SDRAM pins, drive strength set on %s" % (sdram_pins, ", ".join(sdram_changed) or "none"))

    # keep the settings sorted the way the configurator writes them
    settings = sorted(ai.findall("configSetting"), key=lambda e: e.get("configurationId"))
    for st in list(ai):
        ai.remove(st)
    for i, st in enumerate(settings):
        st.tail = "\n    " if i == len(settings) - 1 else "\n      "
        ai.append(st)

    body = ET.tostring(root, encoding="unicode")
    with open(dst, "w", encoding="utf-8", newline="\n") as f:
        f.write('<?xml version="1.0" encoding="UTF-8" standalone="no"?>\n')
        f.write(body)
        f.write("\n")
    print("gen_config: wrote %s (%d modules, %d components, %d pin settings)" %
          (dst, len(keep_ids), len(KEEP_COMPONENTS) + 1, len(settings)))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        fail("usage: gen_config.py <quickstart configuration.xml> <output configuration.xml>")
    main(sys.argv[1], sys.argv[2])
