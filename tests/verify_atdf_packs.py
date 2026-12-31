#!/usr/bin/env python3
"""
VioAVR ATDF Pack Verification Suite

Validates all device descriptor headers under include/vioavr/core/devices/
against all Microchip .atdf files in avr-pack/ for register addresses,
peripheral counts, non-empty descriptor blocks, and interrupt vector indices.

Covered peripherals:
  - ADC (classic, 8x, 10b, EA)
  - Analog Comparator (classic, 8x)
  - EEPROM (vector_index)
  - SPI (classic, 8x)
  - Timers (Timer8, Timer16, TCA, TCB, TCD, TCE)
  - TWI (classic excluding slave-only TWSCRA ATtinys, 8x)
  - USART (classic, 8x)
  - WDT (classic, 8x)
"""

from __future__ import annotations

import argparse
from collections import defaultdict
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET


def parse_int(s: str | None) -> int | None:
    if not s:
        return None
    return int(s.strip().rstrip("UuLl"), 0)


def extract_struct_blocks(text: str, field_name: str) -> list[dict[str, int]]:
    m = re.search(rf"\.{field_name}\s*=\s*\{{\s*\{{", text)
    if not m:
        return []
    start = m.end()
    depth = 2
    i = start
    while i < len(text) and depth > 0:
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
        i += 1
    body = text[start : i - 2]
    items: list[str] = []
    d = 0
    s = None
    for idx, ch in enumerate(body):
        if ch == "{":
            if d == 0:
                s = idx + 1
            d += 1
        elif ch == "}":
            d -= 1
            if d == 0 and s is not None:
                items.append(body[s:idx])
                s = None
    parsed: list[dict[str, int]] = []
    for it in items:
        fields: dict[str, int] = {}
        for fm in re.finditer(r"\.(\w+)\s*=\s*(0x[0-9A-Fa-f]+U?|\d+U?)", it):
            val = parse_int(fm.group(2))
            if val is not None:
                fields[fm.group(1)] = val
        parsed.append(fields)
    return parsed



def extract_single_struct_top(text: str, field_name: str) -> dict[str, int]:
    """Extract top-level scalar fields from .field_name = { ... }, ignoring nested { ... }."""
    m = re.search(rf"\.{field_name}\s*=\s*\{{", text)
    if not m:
        return {}
    start = m.end()
    depth = 1
    i = start
    top_chars: list[str] = []
    while i < len(text) and depth > 0:
        ch = text[i]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
        elif depth == 1:
            top_chars.append(ch)
        i += 1
    top_body = "".join(top_chars)
    fields: dict[str, int] = {}
    for fm in re.finditer(r"\.(\w+)\s*=\s*(0x[0-9A-Fa-f]+U?|\d+U?)", top_body):
        val = parse_int(fm.group(2))
        if val is not None:
            fields[fm.group(1)] = val
    return fields



def get_scalar(text: str, field: str) -> int | None:
    m = re.search(rf"^\s*\.{field}\s*=\s*(0x[0-9A-Fa-f]+U?|\d+U?)", text, re.MULTILINE)
    return parse_int(m.group(1)) if m else None


def get_count(text: str, count_field: str) -> int:
    m = re.search(rf"\.{count_field}\s*=\s*(\d+)U?", text)
    return int(m.group(1)) if m else 0


def parse_atdf(atdf_path: Path):
    root = ET.parse(atdf_path).getroot()
    dev = root.find(".//device")
    assert dev is not None, f"Missing <device> in {atdf_path}"
    dev_name = dev.attrib["name"]
    interrupts = [
        {
            "index": int(i.attrib["index"]),
            "name": i.attrib["name"],
            "mod": i.attrib.get("module-instance", ""),
        }
        for i in dev.findall(".//interrupts/interrupt")
    ]
    reg_groups: dict[tuple[str, str], dict[str, int]] = {}
    for mod in root.findall(".//modules/module"):
        mname = mod.attrib["name"]
        for rg in mod.findall("register-group"):
            regs: dict[str, int] = {}
            for r in rg.findall("register"):
                off = parse_int(r.attrib.get("offset"))
                if off is not None:
                    regs[r.attrib["name"]] = off
            reg_groups[(mname, rg.attrib["name"])] = regs

    periphs: dict[str, list[dict]] = defaultdict(list)
    for mod in dev.findall(".//peripherals/module"):
        mname = mod.attrib["name"]
        for inst in mod.findall("instance"):
            regs: dict[str, int] = {}
            for rg in inst.findall("register-group"):
                n_in_mod = rg.attrib.get("name-in-module", rg.attrib["name"])
                base = parse_int(rg.attrib.get("offset", "0")) or 0
                for rname, roff in reg_groups.get((mname, n_in_mod), {}).items():
                    regs[rname] = base + roff
            periphs[mname].append({"instance": inst.attrib["name"], "regs": regs})
    mem = {}
    for asp in dev.findall(".//address-spaces/address-space"):
        as_id = asp.attrib.get("id", "")
        for seg in asp.findall("memory-segment"):
            sname = seg.attrib.get("name", "")
            stype = seg.attrib.get("type", "")
            if as_id == "prog" and stype == "flash" and sname in ("FLASH", "PROGMEM"):
                mem["flash_size"] = parse_int(seg.attrib.get("size"))
                mem["flash_pagesize"] = parse_int(seg.attrib.get("pagesize"))
            elif as_id == "data" and sname in ("IRAM", "INTERNAL_SRAM"):
                mem["sram_size"] = parse_int(seg.attrib.get("size"))
                mem["sram_start"] = parse_int(seg.attrib.get("start"))
            elif as_id == "eeprom" and sname == "EEPROM":
                mem["eeprom_size"] = parse_int(seg.attrib.get("size"))
            elif as_id == "data" and sname == "EEPROM" and "eeprom_size" not in mem:
                mem["eeprom_size"] = parse_int(seg.attrib.get("size"))
    if "flash_size" not in mem:
        prog_as = dev.find(".//address-spaces/address-space[@id='prog']")
        if prog_as is not None:
            mem["flash_size"] = parse_int(prog_as.attrib.get("size"))
    return dev_name, periphs, interrupts, mem


def find_intr(interrupts: list[dict], mod_inst: str, names: list[str]) -> int | None:
    for n in names:
        for it in interrupts:
            if it["mod"] == mod_inst and it["name"] == n:
                return it["index"]
    for n in names:
        for it in interrupts:
            if it["name"] == n:
                return it["index"]
    return None


def verify_packs(repo_root: Path) -> tuple[int, dict[str, list[str]]]:
    pack_root = repo_root / "avr-pack"
    dev_dir = repo_root / "include" / "vioavr" / "core" / "devices"
    atdf_files = sorted(pack_root.rglob("*.atdf"))
    if not atdf_files:
        raise RuntimeError(f"No .atdf files found under {pack_root}")

    findings: dict[str, list[str]] = defaultdict(list)

    for atdf in atdf_files:
        dev_name, periphs, interrupts, mem = parse_atdf(atdf)
        hdr = dev_dir / f"{dev_name.lower()}.hpp"
        if not hdr.exists():
            findings["MISSING_HEADER"].append(dev_name)
            continue

        txt = hdr.read_text()
        # AVR1 devices (ATtiny11/12/15) list IO offsets in ATDF; VioAVR maps them at +0x20.
        io_bias = 0x20 if dev_name in ("ATtiny11", "ATtiny12", "ATtiny15") else 0

        # ── 1. WDT ──────────────────────────────────────────────────────────
        atdf_wdts = periphs.get("WDT", [])
        hdr_wdt_cnt = get_count(txt, "wdt_count") + get_count(txt, "wdt8x_count")
        if atdf_wdts and hdr_wdt_cnt == 0:
            findings["WDT_MISSING"].append(dev_name)
        elif atdf_wdts:
            w = atdf_wdts[0]
            regs = w["regs"]
            if get_count(txt, "wdt_count") > 0:
                hd = extract_struct_blocks(txt, "wdts")[0]
                atdf_csr = regs.get("WDTCSR") or regs.get("WDTCR") or regs.get("WDT")
                if atdf_csr is not None and hd.get("wdtcsr_address") != atdf_csr + io_bias:
                    findings["WDT_REG"].append(
                        f"{dev_name}: hdr=0x{hd.get('wdtcsr_address', 0):X} atdf=0x{atdf_csr + io_bias:X}"
                    )
                avec = find_intr(interrupts, w["instance"], ["WDT", "WDT_OVERFLOW"])
                if avec is not None and hd.get("vector_index", 0) != avec:
                    findings["WDT_VEC"].append(
                        f"{dev_name}: hdr={hd.get('vector_index', 0)} atdf={avec}"
                    )
            elif get_count(txt, "wdt8x_count") > 0:
                hd = extract_struct_blocks(txt, "wdts8x")[0]
                for fn, rn in [("ctrla_address", "CTRLA"), ("status_address", "STATUS")]:
                    if rn in regs and hd.get(fn) != regs[rn]:
                        findings["WDT8X_REG"].append(
                            f"{dev_name} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}"
                        )

        # ── 2. ADC ──────────────────────────────────────────────────────────
        atdf_adcs = periphs.get("ADC", [])
        hdr_adc_cnt = (
            get_count(txt, "adc_count")
            + get_count(txt, "adc8x_count")
            + get_count(txt, "adc10b_count")
            + get_count(txt, "adcea_count")
        )
        if len(atdf_adcs) != hdr_adc_cnt:
            findings["ADC_COUNT"].append(f"{dev_name}: hdr={hdr_adc_cnt} atdf={len(atdf_adcs)}")
        elif get_count(txt, "adc_count") > 0:
            hd = extract_struct_blocks(txt, "adcs")[0]
            regs = atdf_adcs[0]["regs"]
            adcl = regs.get("ADCL") if "ADCL" in regs else regs.get("ADC")
            adch = regs.get("ADCH") if "ADCH" in regs else (adcl + 1 if adcl is not None else None)
            adcsra = regs.get("ADCSRA") if "ADCSRA" in regs else regs.get("ADCSR")
            for fn, av in [
                ("adcl_address", adcl),
                ("adch_address", adch),
                ("adcsra_address", adcsra),
                ("adcsrb_address", regs.get("ADCSRB")),
                ("admux_address", regs.get("ADMUX") or regs.get("ADMUXA")),
                ("didr0_address", regs.get("DIDR0")),
                ("didr2_address", regs.get("DIDR2")),
            ]:
                if av is not None and hd.get(fn) != av + io_bias:
                    findings["ADC_REG"].append(
                        f"{dev_name} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{av + io_bias:X}"
                    )
            avec = find_intr(interrupts, atdf_adcs[0]["instance"], ["ADC", "ADC_READY", "ADC_ADC"])
            if avec is not None and hd.get("vector_index", 0) != avec:
                findings["ADC_VEC"].append(f"{dev_name}: hdr={hd.get('vector_index', 0)} atdf={avec}")
        elif get_count(txt, "adc8x_count") > 0:
            for ad, hd in zip(atdf_adcs, extract_struct_blocks(txt, "adcs8x")):
                regs = ad["regs"]
                for fn, rn in [
                    ("ctrla_address", "CTRLA"),
                    ("ctrlb_address", "CTRLB"),
                    ("ctrlc_address", "CTRLC"),
                    ("muxpos_address", "MUXPOS"),
                    ("command_address", "COMMAND"),
                    ("intctrl_address", "INTCTRL"),
                    ("intflags_address", "INTFLAGS"),
                    ("res_address", "RES"),
                    ("status_address", "STATUS"),
                ]:
                    if rn in regs and hd.get(fn) != regs[rn]:
                        findings["ADC8X_REG"].append(
                            f"{dev_name} {ad['instance']} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}"
                        )
                rvec = find_intr(interrupts, ad["instance"], ["RESRDY"])
                wvec = find_intr(interrupts, ad["instance"], ["WCMP", "WCOMP"])
                if rvec is not None and hd.get("res_ready_vector_index", 0) != rvec:
                    findings["ADC8X_VEC"].append(
                        f"{dev_name} {ad['instance']} RESRDY: hdr={hd.get('res_ready_vector_index', 0)} atdf={rvec}"
                    )
                if wvec is not None and hd.get("wcomp_vector_index", 0) != wvec:
                    findings["ADC8X_VEC"].append(
                        f"{dev_name} {ad['instance']} WCOMP: hdr={hd.get('wcomp_vector_index', 0)} atdf={wvec}"
                    )
        elif get_count(txt, "adc10b_count") > 0:
            for ad, hd in zip(atdf_adcs, extract_struct_blocks(txt, "adcs10b")):
                regs = ad["regs"]
                for fn, rn in [
                    ("ctrla_address", "CTRLA"),
                    ("command_address", "COMMAND"),
                    ("intctrl_address", "INTCTRL"),
                    ("intflags_address", "INTFLAGS"),
                    ("status_address", "STATUS"),
                    ("muxpos_address", "MUXPOS"),
                    ("result_address", "RESULT"),
                ]:
                    if rn in regs and hd.get(fn) != regs[rn]:
                        findings["ADC10B_REG"].append(
                            f"{dev_name} {ad['instance']} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}"
                        )
                for fn, iname in [
                    ("resrdy_vector_index", "RESRDY"),
                    ("samprdy_vector_index", "SAMPRDY"),
                    ("wcmp_vector_index", "WCMP"),
                ]:
                    av = find_intr(interrupts, ad["instance"], [iname])
                    if av is not None and hd.get(fn, 0) != av:
                        findings["ADC10B_VEC"].append(
                            f"{dev_name} {ad['instance']} {iname}: hdr={hd.get(fn, 0)} atdf={av}"
                        )
        elif get_count(txt, "adcea_count") > 0:
            for ad, hd in zip(atdf_adcs, extract_struct_blocks(txt, "adceas")):
                regs = ad["regs"]
                for fn, rn in [
                    ("ctrla_address", "CTRLA"),
                    ("command_address", "COMMAND"),
                    ("intctrl_address", "INTCTRL"),
                    ("intflags_address", "INTFLAGS"),
                    ("status_address", "STATUS"),
                    ("muxpos_address", "MUXPOS"),
                    ("result_address", "RESULT"),
                ]:
                    if rn in regs and hd.get(fn) != regs[rn]:
                        findings["ADCEA_REG"].append(
                            f"{dev_name} {ad['instance']} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}"
                        )
                for fn, iname in [
                    ("error_vector_index", "ERROR"),
                    ("resrdy_vector_index", "RESRDY"),
                    ("samprdy_vector_index", "SAMPRDY"),
                ]:
                    av = find_intr(interrupts, ad["instance"], [iname])
                    if av is not None and hd.get(fn, 0) != av:
                        findings["ADCEA_VEC"].append(
                            f"{dev_name} {ad['instance']} {iname}: hdr={hd.get(fn, 0)} atdf={av}"
                        )

        # ── 3. SPI ──────────────────────────────────────────────────────────
        atdf_spis = periphs.get("SPI", [])
        hdr_spi_cnt = get_count(txt, "spi_count") + get_count(txt, "spi8x_count")
        if len(atdf_spis) != hdr_spi_cnt:
            findings["SPI_COUNT"].append(f"{dev_name}: hdr={hdr_spi_cnt} atdf={len(atdf_spis)}")
        elif get_count(txt, "spi_count") > 0:
            for idx, (sp, hd) in enumerate(zip(atdf_spis, extract_struct_blocks(txt, "spis"))):
                regs = sp["regs"]
                for fn, rb in [("spcr_address", "SPCR"), ("spsr_address", "SPSR"), ("spdr_address", "SPDR")]:
                    av = regs.get(rb) or regs.get(f"{rb}{idx}")
                    if av is not None and hd.get(fn) != av:
                        findings["SPI_REG"].append(
                            f"{dev_name} {sp['instance']} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{av:X}"
                        )
                av = find_intr(interrupts, sp["instance"], [f"SPI{idx}_STC", "SPI_STC", "SPI__STC", "SPI"])
                if av is not None and hd.get("vector_index", 0) != av:
                    findings["SPI_VEC"].append(
                        f"{dev_name} {sp['instance']}: hdr={hd.get('vector_index', 0)} atdf={av}"
                    )
        elif get_count(txt, "spi8x_count") > 0:
            for sp, hd in zip(atdf_spis, extract_struct_blocks(txt, "spis8x")):
                regs = sp["regs"]
                for fn, rn in [
                    ("ctrla_address", "CTRLA"),
                    ("ctrlb_address", "CTRLB"),
                    ("intctrl_address", "INTCTRL"),
                    ("intflags_address", "INTFLAGS"),
                    ("data_address", "DATA"),
                ]:
                    if rn in regs and hd.get(fn) != regs[rn]:
                        findings["SPI8X_REG"].append(
                            f"{dev_name} {sp['instance']} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}"
                        )
                av = find_intr(interrupts, sp["instance"], ["INT"])
                if av is not None and hd.get("vector_index", 0) != av:
                    findings["SPI8X_VEC"].append(
                        f"{dev_name} {sp['instance']}: hdr={hd.get('vector_index', 0)} atdf={av}"
                    )

        # ── 4. TWI ──────────────────────────────────────────────────────────
        atdf_twis = periphs.get("TWI", [])
        hdr_twi_cnt = get_count(txt, "twi_count") + get_count(txt, "twi8x_count")
        if len(atdf_twis) != hdr_twi_cnt:
            findings["TWI_COUNT"].append(f"{dev_name}: hdr={hdr_twi_cnt} atdf={len(atdf_twis)}")
        elif get_count(txt, "twi_count") > 0:
            for idx, (tw, hd) in enumerate(zip(atdf_twis, extract_struct_blocks(txt, "twis"))):
                regs = tw["regs"]
                if "TWSCRA" in regs:
                    continue  # Slave-only ATtiny TWI hardware (not classic TWBR/TWCR)
                for fn, rb in [
                    ("twbr_address", "TWBR"),
                    ("twsr_address", "TWSR"),
                    ("twar_address", "TWAR"),
                    ("twdr_address", "TWDR"),
                    ("twcr_address", "TWCR"),
                    ("twamr_address", "TWAMR"),
                ]:
                    av = regs.get(rb) or regs.get(f"{rb}{idx}")
                    if av is not None and hd.get(fn) != av:
                        findings["TWI_REG"].append(
                            f"{dev_name} {tw['instance']} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{av:X}"
                        )
                av = find_intr(interrupts, tw["instance"], [f"TWI{idx}", "TWI"])
                if av is not None and hd.get("vector_index", 0) != av:
                    findings["TWI_VEC"].append(
                        f"{dev_name} {tw['instance']}: hdr={hd.get('vector_index', 0)} atdf={av}"
                    )
        elif get_count(txt, "twi8x_count") > 0:
            for tw, hd in zip(atdf_twis, extract_struct_blocks(txt, "twis8x")):
                regs = tw["regs"]
                for fn, rn in [
                    ("mctrla_address", "MCTRLA"),
                    ("mctrlb_address", "MCTRLB"),
                    ("mstatus_address", "MSTATUS"),
                    ("mbaud_address", "MBAUD"),
                    ("maddr_address", "MADDR"),
                    ("mdata_address", "MDATA"),
                    ("sctrla_address", "SCTRLA"),
                    ("sctrlb_address", "SCTRLB"),
                    ("sstatus_address", "SSTATUS"),
                    ("saddr_address", "SADDR"),
                    ("sdata_address", "SDATA"),
                    ("saddrmask_address", "SADDRMASK"),
                ]:
                    if rn in regs and hd.get(fn) != regs[rn]:
                        findings["TWI8X_REG"].append(
                            f"{dev_name} {tw['instance']} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}"
                        )
                for fn, iname in [("master_vector_index", "TWIM"), ("slave_vector_index", "TWIS")]:
                    av = find_intr(interrupts, tw["instance"], [iname])
                    if av is not None and hd.get(fn, 0) != av:
                        findings["TWI8X_VEC"].append(
                            f"{dev_name} {tw['instance']} {iname}: hdr={hd.get(fn, 0)} atdf={av}"
                        )

        # ── 5. USART ────────────────────────────────────────────────────────
        atdf_usarts = periphs.get("USART", [])
        hdr_uart_cnt = get_count(txt, "uart_count") + get_count(txt, "uart8x_count")
        if len(atdf_usarts) != hdr_uart_cnt:
            findings["USART_COUNT"].append(f"{dev_name}: hdr={hdr_uart_cnt} atdf={len(atdf_usarts)}")
        elif get_count(txt, "uart_count") > 0:
            def _inst_key(u: dict) -> int:
                m = re.search(r"(\d+)$", u["instance"])
                return int(m.group(1)) if m else 0

            for us, hd in zip(sorted(atdf_usarts, key=_inst_key), extract_struct_blocks(txt, "uarts")):
                regs = us["regs"]
                m = re.search(r"(\d+)$", us["instance"])
                suf = m.group(1) if m else ""
                udr = regs.get(f"UDR{suf}") if f"UDR{suf}" in regs else regs.get("UDR")
                ucsra = regs.get(f"UCSR{suf}A") if f"UCSR{suf}A" in regs else regs.get("UCSRA")
                ucsrb = regs.get(f"UCSR{suf}B") if f"UCSR{suf}B" in regs else regs.get("UCSRB")
                ucsrc = regs.get(f"UCSR{suf}C") if f"UCSR{suf}C" in regs else regs.get("UCSRC")
                ubrrl = (
                    regs.get(f"UBRR{suf}L")
                    if f"UBRR{suf}L" in regs
                    else (
                        regs.get("UBRRL")
                        if "UBRRL" in regs
                        else (regs.get(f"UBRR{suf}") if f"UBRR{suf}" in regs else regs.get("UBRR"))
                    )
                )
                ubrrh = (
                    regs.get(f"UBRR{suf}H")
                    if f"UBRR{suf}H" in regs
                    else (regs.get("UBRRH") if "UBRRH" in regs else (ubrrl + 1 if ubrrl is not None else None))
                )
                for fn, av in [
                    ("udr_address", udr),
                    ("ucsra_address", ucsra),
                    ("ucsrb_address", ucsrb),
                    ("ucsrc_address", ucsrc),
                    ("ubrrl_address", ubrrl),
                    ("ubrrh_address", ubrrh),
                ]:
                    if av is not None and hd.get(fn) != av:
                        findings["USART_REG"].append(
                            f"{dev_name} {us['instance']} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{av:X}"
                        )
                rxv = find_intr(
                    interrupts,
                    us["instance"],
                    [f"USART{suf}_RX", f"USART{suf}__RX", f"USART{suf}_RXC", f"USART{suf}__RXC", "USART_RX", "USART__RX", "USART_RXC", "USART__RXC"],
                )
                udrev = find_intr(
                    interrupts,
                    us["instance"],
                    [f"USART{suf}_UDRE", f"USART{suf}__UDRE", f"USART{suf}_DRE", "USART_UDRE", "USART__UDRE", "USART_DRE"],
                )
                txv = find_intr(
                    interrupts,
                    us["instance"],
                    [f"USART{suf}_TX", f"USART{suf}__TX", f"USART{suf}_TXC", f"USART{suf}__TXC", "USART_TX", "USART__TX", "USART_TXC", "USART__TXC"],
                )
                for fn, av in [("rx_vector_index", rxv), ("udre_vector_index", udrev), ("tx_vector_index", txv)]:
                    if av is not None and hd.get(fn, 0) != av:
                        findings["USART_VEC"].append(
                            f"{dev_name} {us['instance']} {fn}: hdr={hd.get(fn, 0)} atdf={av}"
                        )
        elif get_count(txt, "uart8x_count") > 0:
            for us, hd in zip(atdf_usarts, extract_struct_blocks(txt, "uarts8x")):
                regs = us["regs"]
                for fn, rn in [
                    ("ctrla_address", "CTRLA"),
                    ("ctrlb_address", "CTRLB"),
                    ("ctrlc_address", "CTRLC"),
                    ("status_address", "STATUS"),
                    ("baud_address", "BAUD"),
                    ("rxdata_address", "RXDATAL"),
                    ("txdata_address", "TXDATAL"),
                ]:
                    if rn in regs and hd.get(fn) != regs[rn]:
                        findings["USART8X_REG"].append(
                            f"{dev_name} {us['instance']} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}"
                        )
                for fn, iname in [("rx_vector_index", "RXC"), ("dre_vector_index", "DRE"), ("tx_vector_index", "TXC")]:
                    av = find_intr(interrupts, us["instance"], [iname])
                    if av is not None and hd.get(fn, 0) != av:
                        findings["USART8X_VEC"].append(
                            f"{dev_name} {us['instance']} {iname}: hdr={hd.get(fn, 0)} atdf={av}"
                        )

        # ── 6. Analog Comparator ────────────────────────────────────────────
        atdf_acs = periphs.get("AC", [])
        if get_count(txt, "ac_count") > 0:
            for idx, (ac, hd) in enumerate(zip(atdf_acs, extract_struct_blocks(txt, "acs"))):
                acsr = ac["regs"].get("ACSR") or ac["regs"].get(f"ACSR{idx}")
                if acsr is not None and hd.get("acsr_address") != acsr + io_bias:
                    findings["AC_REG"].append(
                        f"{dev_name}: hdr=0x{hd.get('acsr_address', 0):X} atdf=0x{acsr + io_bias:X}"
                    )
                av = find_intr(
                    interrupts,
                    ac["instance"],
                    ["ANA_COMP", "ANALOG_COMP", f"ANALOG_COMP_{idx}", f"ANA_COMP{idx}", "AC", "AC_COMP"],
                )
                if av is not None and hd.get("vector_index", 0) != av:
                    findings["AC_VEC"].append(f"{dev_name}: hdr={hd.get('vector_index', 0)} atdf={av}")
        elif get_count(txt, "ac8x_count") > 0:
            for ac, hd in zip(atdf_acs, extract_struct_blocks(txt, "acs8x")):
                regs = ac["regs"]
                for fn, rn in [
                    ("ctrla_address", "CTRLA"),
                    ("muxctrla_address", "MUXCTRLA"),
                    ("dacctrla_address", "DACREF"),
                    ("intctrl_address", "INTCTRL"),
                    ("status_address", "STATUS"),
                ]:
                    if rn in regs and hd.get(fn) != regs[rn]:
                        findings["AC8X_REG"].append(
                            f"{dev_name} {ac['instance']} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}"
                        )
                av = find_intr(interrupts, ac["instance"], ["AC"])
                if av is not None and hd.get("vector_index", 0) != av:
                    findings["AC8X_VEC"].append(
                        f"{dev_name} {ac['instance']}: hdr={hd.get('vector_index', 0)} atdf={av}"
                    )

        # ── 7. Timers (Timer8, Timer16, TCA, TCB, TCD, TCE) ─────────────────
        if get_count(txt, "timer8_count") > 0:
            for idx, hd in enumerate(extract_struct_blocks(txt, "timers8")[: get_count(txt, "timer8_count")]):
                if not hd:
                    findings["T8_EMPTY"].append(f"{dev_name}[{idx}]")
                    continue
                tidx = hd.get("timer_index", idx)
                for fn, names in [
                    ("overflow_vector_index", [f"TIMER{tidx}_OVF", f"TIM{tidx}_OVF", f"TIMER{tidx}_OVF0", f"TC{tidx}_OVF"]),
                    ("compare_a_vector_index", [f"TIMER{tidx}_COMPA", f"TIM{tidx}_COMPA", f"TIMER{tidx}_COMP", f"TC{tidx}_COMPA"]),
                    ("compare_b_vector_index", [f"TIMER{tidx}_COMPB", f"TIM{tidx}_COMPB", f"TC{tidx}_COMPB"]),
                ]:
                    av = find_intr(interrupts, f"TC{tidx}", names)
                    if av is not None and hd.get(fn, 0) != av:
                        findings["T8_VEC"].append(
                            f"{dev_name} TC{tidx} {fn}: hdr={hd.get(fn, 0)} atdf={av}"
                        )

        if get_count(txt, "timer16_count") > 0:
            for idx, hd in enumerate(extract_struct_blocks(txt, "timers16")[: get_count(txt, "timer16_count")]):
                if not hd or hd.get("tcnt_address", 0) == 0:
                    findings["T16_EMPTY"].append(f"{dev_name}[{idx}]")
                    continue
                tidx = hd.get("timer_index", 1)
                for fn, names in [
                    ("overflow_vector_index", [f"TIMER{tidx}_OVF", f"TIM{tidx}_OVF", f"TC{tidx}_OVF"]),
                    ("capture_vector_index", [f"TIMER{tidx}_CAPT", f"TIM{tidx}_CAPT", f"TC{tidx}_CAPT"]),
                    ("compare_a_vector_index", [f"TIMER{tidx}_COMPA", f"TIM{tidx}_COMPA", f"TC{tidx}_COMPA"]),
                    ("compare_b_vector_index", [f"TIMER{tidx}_COMPB", f"TIM{tidx}_COMPB", f"TC{tidx}_COMPB"]),
                    ("compare_c_vector_index", [f"TIMER{tidx}_COMPC", f"TIM{tidx}_COMPC", f"TC{tidx}_COMPC"]),
                ]:
                    av = find_intr(interrupts, f"TC{tidx}", names)
                    if av is not None and hd.get(fn, 0) != av:
                        findings["T16_VEC"].append(
                            f"{dev_name} TC{tidx} {fn}: hdr={hd.get(fn, 0)} atdf={av}"
                        )

        for mod_key, cnt_f, arr_f, reg_pairs, vec_pairs in [
            (
                "TCA",
                "tca_count",
                "timers_tca",
                [("ctrla_address", "CTRLA"), ("ctrlb_address", "CTRLB"), ("intctrl_address", "INTCTRL"), ("intflags_address", "INTFLAGS"), ("tcnt_address", "CNT"), ("period_address", "PER"), ("cmp0_address", "CMP0"), ("cmp1_address", "CMP1"), ("cmp2_address", "CMP2")],
                [("luf_ovf_vector_index", ["OVF", "LUNF"]), ("hunf_vector_index", ["HUNF"]), ("cmp0_vector_index", ["CMP0"]), ("cmp1_vector_index", ["CMP1"]), ("cmp2_vector_index", ["CMP2"])],
            ),
            (
                "TCB",
                "tcb_count",
                "timers_tcb",
                [("ctrla_address", "CTRLA"), ("ctrlb_address", "CTRLB"), ("intctrl_address", "INTCTRL"), ("intflags_address", "INTFLAGS"), ("cnt_address", "CNT"), ("ccmp_address", "CCMP")],
                [("vector_index", ["INT"])],
            ),
            (
                "TCE",
                "tce_count",
                "timers_tce",
                [("ctrla_address", "CTRLA"), ("ctrlb_address", "CTRLB"), ("intctrl_address", "INTCTRL"), ("intflags_address", "INTFLAGS"), ("tcnt_address", "CNT"), ("period_address", "PER"), ("cmp0_address", "CMP0")],
                [("ovf_vector_index", ["OVF"]), ("cmp0_vector_index", ["CMP0"]), ("cmp1_vector_index", ["CMP1"]), ("cmp2_vector_index", ["CMP2"])],
            ),
        ]:
            atdf_list = periphs.get(mod_key, [])
            if len(atdf_list) != get_count(txt, cnt_f):
                findings[f"{mod_key}_COUNT"].append(f"{dev_name}: hdr={get_count(txt, cnt_f)} atdf={len(atdf_list)}")
            elif atdf_list:
                for tc, hd in zip(atdf_list, extract_struct_blocks(txt, arr_f)):
                    regs = tc["regs"]
                    for fn, rn in reg_pairs:
                        if rn in regs and hd.get(fn) != regs[rn]:
                            findings[f"{mod_key}_REG"].append(
                                f"{dev_name} {tc['instance']} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}"
                            )
                    for fn, inames in vec_pairs:
                        av = find_intr(interrupts, tc["instance"], inames)
                        if av is not None and hd.get(fn, 0) != av:
                            findings[f"{mod_key}_VEC"].append(
                                f"{dev_name} {tc['instance']} {fn}: hdr={hd.get(fn, 0)} atdf={av}"
                            )

        atdf_tcds = periphs.get("TCD", [])
        if len(atdf_tcds) != get_count(txt, "tcd_count"):
            findings["TCD_COUNT"].append(f"{dev_name}: hdr={get_count(txt, 'tcd_count')} atdf={len(atdf_tcds)}")
        elif atdf_tcds:
            for tc, hd in zip(atdf_tcds, extract_struct_blocks(txt, "timers_tcd")):
                ctrla = tc["regs"].get("CTRLA")
                if ctrla is not None and hd.get("base_address", 0) != ctrla and hd.get("ctrla_address", 0) != ctrla:
                    findings["TCD_REG"].append(
                        f"{dev_name} {tc['instance']}: base=0x{hd.get('base_address', 0):X} ctrla=0x{hd.get('ctrla_address', 0):X} atdf=0x{ctrla:X}"
                    )
                for fn, iname in [("ovf_vector_index", "OVF"), ("trig_vector_index", "TRIG")]:
                    av = find_intr(interrupts, tc["instance"], [iname])
                    if av is not None and hd.get(fn, 0) != av:
                        findings["TCD_VEC"].append(
                            f"{dev_name} {tc['instance']} {iname}: hdr={hd.get(fn, 0)} atdf={av}"
                        )


        # ── 8. RTC, CCL, EVSYS, DAC, USI, NVMCTRL ──────────────────────────
        atdf_rtcs = periphs.get("RTC", [])
        if len(atdf_rtcs) != get_count(txt, "rtc_count"):
            findings["RTC_COUNT"].append(f"{dev_name}: hdr={get_count(txt, 'rtc_count')} atdf={len(atdf_rtcs)}")
        elif atdf_rtcs:
            hd = extract_struct_blocks(txt, "timers_rtc")[0]
            regs = atdf_rtcs[0]["regs"]
            for fn, rn in [
                ("ctrla_address", "CTRLA"), ("status_address", "STATUS"), ("intctrl_address", "INTCTRL"),
                ("intflags_address", "INTFLAGS"), ("cnt_address", "CNT"), ("per_address", "PER"),
                ("cmp_address", "CMP"), ("pitctrla_address", "PITCTRLA"), ("pitstatus_address", "PITSTATUS"),
                ("pitintctrl_address", "PITINTCTRL"), ("pitintflags_address", "PITINTFLAGS"),
            ]:
                if rn in regs and hd.get(fn) != regs[rn]:
                    findings["RTC_REG"].append(f"{dev_name} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}")
            for fn, inames in [("ovf_vector_index", ["CNT", "OVF"]), ("pit_vector_index", ["PIT"])]:
                av = find_intr(interrupts, "RTC", inames)
                if av is not None and hd.get(fn, 0) != av:
                    findings["RTC_VEC"].append(f"{dev_name} {fn}: hdr={hd.get(fn, 0)} atdf={av}")

        atdf_ccls = periphs.get("CCL", [])
        if atdf_ccls:
            hd = extract_single_struct_top(txt, "ccl")
            regs = atdf_ccls[0]["regs"]
            if "CTRLA" in regs and hd.get("ctrla_address") != regs["CTRLA"]:
                findings["CCL_REG"].append(f"{dev_name}: hdr=0x{hd.get('ctrla_address', 0):X} atdf=0x{regs['CTRLA']:X}")
            av = find_intr(interrupts, "CCL", ["CCL"])
            if av is not None and hd.get("vector_index", 0) != av:
                findings["CCL_VEC"].append(f"{dev_name}: hdr={hd.get('vector_index', 0)} atdf={av}")

        atdf_ev = periphs.get("EVSYS", [])
        if atdf_ev:
            hd = extract_single_struct_top(txt, "evsys")
            regs = atdf_ev[0]["regs"]
            strobe = regs.get("STROBE") or regs.get("SWEVENTA") or regs.get("ASYNCSTROBE")
            if strobe is not None and hd.get("strobe_address") != strobe:
                findings["EVSYS_REG"].append(f"{dev_name}: strobe hdr=0x{hd.get('strobe_address', 0):X} atdf=0x{strobe:X}")

        atdf_dacs = periphs.get("DAC", [])
        hdr_dac_cnt = get_count(txt, "dac_count") + get_count(txt, "dac8x_count")
        if len(atdf_dacs) != hdr_dac_cnt:
            findings["DAC_COUNT"].append(f"{dev_name}: hdr={hdr_dac_cnt} atdf={len(atdf_dacs)}")
        elif get_count(txt, "dac_count") > 0:
            hd = extract_struct_blocks(txt, "dacs")[0]
            regs = atdf_dacs[0]["regs"]
            for fn, rn in [("dacon_address", "DACON"), ("dacl_address", "DACL"), ("dach_address", "DACH")]:
                if rn in regs and hd.get(fn) != regs[rn]:
                    findings["DAC_REG"].append(f"{dev_name} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}")
        elif get_count(txt, "dac8x_count") > 0:
            for da, hd in zip(atdf_dacs, extract_struct_blocks(txt, "dacs8x")):
                regs = da["regs"]
                if "CTRLA" in regs and hd.get("ctrla_address") != regs["CTRLA"]:
                    findings["DAC8X_REG"].append(f"{dev_name} {da['instance']} CTRLA: hdr=0x{hd.get('ctrla_address', 0):X} atdf=0x{regs['CTRLA']:X}")
                dreg = regs.get("DATA") if "DATA" in regs else regs.get("DATAL")
                if dreg is not None and hd.get("data_address") != dreg:
                    findings["DAC8X_REG"].append(f"{dev_name} {da['instance']} DATA: hdr=0x{hd.get('data_address', 0):X} atdf=0x{dreg:X}")

        atdf_usis = periphs.get("USI", [])
        if len(atdf_usis) != get_count(txt, "usi_count"):
            findings["USI_COUNT"].append(f"{dev_name}: hdr={get_count(txt, 'usi_count')} atdf={len(atdf_usis)}")
        elif atdf_usis:
            hd = extract_struct_blocks(txt, "usis")[0]
            regs = atdf_usis[0]["regs"]
            for fn, rn in [("usicr_address", "USICR"), ("usisr_address", "USISR"), ("usidr_address", "USIDR"), ("usibr_address", "USIBR")]:
                if rn in regs and hd.get(fn) != regs[rn]:
                    findings["USI_REG"].append(f"{dev_name} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}")
            sv = find_intr(interrupts, "USI", ["USI_START", "USI_STRT", "USI_STR"])
            ov = find_intr(interrupts, "USI", ["USI_OVF", "USI_OVERFLOW"])
            if sv is not None and hd.get("start_vector_index", 0) != sv:
                findings["USI_VEC"].append(f"{dev_name} START: hdr={hd.get('start_vector_index', 0)} atdf={sv}")
            if ov is not None and hd.get("overflow_vector_index", 0) != ov:
                findings["USI_VEC"].append(f"{dev_name} OVF: hdr={hd.get('overflow_vector_index', 0)} atdf={ov}")

        atdf_nvms = periphs.get("NVMCTRL", [])
        if len(atdf_nvms) != get_count(txt, "nvm_ctrl_count"):
            findings["NVM_COUNT"].append(f"{dev_name}: hdr={get_count(txt, 'nvm_ctrl_count')} atdf={len(atdf_nvms)}")
        elif atdf_nvms:
            hd = extract_struct_blocks(txt, "nvm_ctrls")[0]
            regs = atdf_nvms[0]["regs"]
            for fn, rn in [("ctrla_address", "CTRLA"), ("ctrlb_address", "CTRLB"), ("status_address", "STATUS"), ("intctrl_address", "INTCTRL"), ("intflags_address", "INTFLAGS"), ("addr_address", "ADDR"), ("data_address", "DATA")]:
                if rn in regs and hd.get(fn) != regs[rn]:
                    findings["NVM_REG"].append(f"{dev_name} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{regs[rn]:X}")
            av = find_intr(interrupts, "NVMCTRL", ["EE", "EEREADY"])
            if av is not None and hd.get("vector_index", 0) != av:
                findings["NVM_VEC"].append(f"{dev_name}: hdr={hd.get('vector_index', 0)} atdf={av}")


        # ── 9. Memory, CPU regs, BOD, ZCD, PORT8X, LCD ──────────────────────
        root_el = ET.parse(atdf).getroot()
        dev_el = root_el.find(".//device")
        assert dev_el is not None
        segs: dict[tuple[str, str], tuple[int | None, int | None]] = {}
        for asp in dev_el.findall(".//address-spaces/address-space"):
            for seg in asp.findall("memory-segment"):
                segs[(asp.attrib["id"], seg.attrib["name"])] = (
                    parse_int(seg.attrib.get("start")),
                    parse_int(seg.attrib.get("size")),
                )
        flash_seg = segs.get(("prog", "FLASH")) or segs.get(("prog", "PROGMEM"))
        if flash_seg and flash_seg[1]:
            if get_scalar(txt, "flash_words") != flash_seg[1] // 2:
                findings["FLASH_WORDS"].append(f"{dev_name}: hdr={get_scalar(txt, 'flash_words')} atdf={flash_seg[1] // 2}")
        sram_seg = segs.get(("data", "IRAM")) or segs.get(("data", "INTERNAL_SRAM")) or segs.get(("data", "SRAM"))
        if sram_seg and sram_seg[1]:
            if get_scalar(txt, "sram_bytes") != sram_seg[1]:
                findings["SRAM_BYTES"].append(f"{dev_name}: hdr={get_scalar(txt, 'sram_bytes')} atdf={sram_seg[1]}")
            hs = get_scalar(txt, "sram_start")
            if hs is not None and hs != sram_seg[0]:
                findings["SRAM_START"].append(f"{dev_name}: hdr=0x{hs:X} atdf=0x{sram_seg[0]:X}")
        ee_seg = segs.get(("eeprom", "EEPROM")) or segs.get(("data", "EEPROM"))
        if ee_seg and ee_seg[1]:
            if get_scalar(txt, "eeprom_bytes") != ee_seg[1]:
                findings["EEPROM_BYTES"].append(f"{dev_name}: hdr={get_scalar(txt, 'eeprom_bytes')} atdf={ee_seg[1]}")
        max_ivec = max((i["index"] for i in interrupts), default=0) + 1
        hic = get_scalar(txt, "interrupt_vector_count")
        if hic is not None and hic < max_ivec:
            findings["IVEC_COUNT"].append(f"{dev_name}: hdr={hic} needed={max_ivec}")

        cpu_regs = periphs.get("CPU", [{}])[0].get("regs", {})
        for fn, rn in [("spl_address", "SPL"), ("sph_address", "SPH"), ("sreg_address", "SREG"), ("rampz_address", "RAMPZ"), ("eind_address", "EIND")]:
            if rn in cpu_regs:
                default = {"spl_address": 0x5D, "sph_address": 0x5E, "sreg_address": 0x5F}.get(fn, 0)
                hv = get_scalar(txt, fn)
                actual = hv if hv is not None else default
                if actual != cpu_regs[rn] + io_bias:
                    findings["CPU_REG"].append(f"{dev_name} {fn}: hdr=0x{actual:X} atdf=0x{cpu_regs[rn] + io_bias:X}")

        if "BOD" in periphs:
            hd = extract_single_struct_top(txt, "bod")
            av = find_intr(interrupts, "BOD", ["VLM"])
            if av is not None and hd.get("vlm_vector_index", 0) != av:
                findings["BOD_VEC"].append(f"{dev_name}: hdr={hd.get('vlm_vector_index', 0)} atdf={av}")

        atdf_zcds = periphs.get("ZCD", [])
        if len(atdf_zcds) != get_count(txt, "zcd_count"):
            findings["ZCD_COUNT"].append(f"{dev_name}: hdr={get_count(txt, 'zcd_count')} atdf={len(atdf_zcds)}")
        elif atdf_zcds:
            for z, hd in zip(atdf_zcds, extract_struct_blocks(txt, "zcds")):
                av = find_intr(interrupts, z["instance"], ["ZCD"])
                if av is not None and hd.get("vector_index", 0) != av:
                    findings["ZCD_VEC"].append(f"{dev_name} {z['instance']}: hdr={hd.get('vector_index', 0)} atdf={av}")

        atdf_ports8x = {pt["instance"]: pt["regs"] for pt in periphs.get("PORT", []) if "DIR" in pt["regs"]}
        if atdf_ports8x:
            for pm in re.finditer(r'\{\s*"(PORT[A-Z])"\s*,([^}]+)\}', txt):
                pname = pm.group(1)
                if pname not in atdf_ports8x:
                    continue
                regs = atdf_ports8x[pname]
                vals = [parse_int(x) for x in pm.group(2).split(",") if x.strip()]
                if len(vals) >= 10 and "PIN0CTRL" in regs and vals[9] != regs["PIN0CTRL"]:
                    findings["PORT8X_PINCTRL"].append(f"{dev_name} {pname}: hdr=0x{vals[9] or 0:X} atdf=0x{regs['PIN0CTRL']:X}")
                av = find_intr(interrupts, pname, ["PORT"])
                if av is not None and len(vals) >= 13 and vals[12] != av:
                    findings["PORT8X_VEC"].append(f"{dev_name} {pname}: hdr={vals[12]} atdf={av}")

        atdf_lcds = periphs.get("LCD", [])
        if len(atdf_lcds) != get_count(txt, "lcd_count"):
            findings["LCD_COUNT"].append(f"{dev_name}: hdr={get_count(txt, 'lcd_count')} atdf={len(atdf_lcds)}")

        # ── Branch 2: Memory segments, CPU CCP, EEPROM regs, & classic GPR collision check ──
        h_flash = get_scalar(txt, "flash_words")
        if mem.get("flash_size") is not None and h_flash is not None and h_flash * 2 != mem["flash_size"]:
            findings["FLASH_SIZE"].append(f"{dev_name}: hdr={h_flash * 2} atdf={mem['flash_size']}")
        h_sram = get_scalar(txt, "sram_bytes")
        if mem.get("sram_size") is not None and h_sram is not None and h_sram != mem["sram_size"]:
            findings["SRAM_SIZE"].append(f"{dev_name}: hdr={h_sram} atdf={mem['sram_size']}")
        h_sram_st = get_scalar(txt, "sram_start")
        if mem.get("sram_start") is not None and h_sram_st is not None and h_sram_st != mem["sram_start"]:
            findings["SRAM_START"].append(f"{dev_name}: hdr=0x{h_sram_st:X} atdf=0x{mem['sram_start']:X}")
        h_eep = get_scalar(txt, "eeprom_bytes")
        if mem.get("eeprom_size") is not None and h_eep is not None and h_eep != mem["eeprom_size"]:
            findings["EEPROM_SIZE"].append(f"{dev_name}: hdr={h_eep} atdf={mem['eeprom_size']}")
        h_ps = get_scalar(txt, "flash_page_size")
        if mem.get("flash_pagesize") is not None and h_ps is not None and h_ps != mem["flash_pagesize"]:
            findings["FLASH_PAGESIZE"].append(f"{dev_name}: hdr={h_ps} atdf={mem['flash_pagesize']}")
        h_vec_cnt = get_scalar(txt, "interrupt_vector_count")
        if interrupts and h_vec_cnt is not None:
            max_idx = max(it["index"] for it in interrupts)
            if h_vec_cnt <= max_idx:
                findings["VEC_COUNT_TOO_SMALL"].append(f"{dev_name}: hdr={h_vec_cnt} max_atdf_idx={max_idx}")

        cpu_mods = periphs.get("CPU", [])
        if cpu_mods and "CCP" in cpu_mods[0]["regs"]:
            expected_ccp = cpu_mods[0]["regs"]["CCP"] + io_bias
            actual_ccp = get_scalar(txt, "ccp_address") or 0
            if actual_ccp != expected_ccp:
                findings["CPU_CCP"].append(f"{dev_name}: hdr=0x{actual_ccp:X} atdf=0x{expected_ccp:X}")

        eep_mods = periphs.get("EEPROM", [])
        if eep_mods and get_count(txt, "eeprom_count") > 0:
            hd = extract_struct_blocks(txt, "eeproms")[0]
            eregs = eep_mods[0]["regs"]
            eearl = eregs.get("EEARL") if "EEARL" in eregs else eregs.get("EEAR")
            for fn, av in [
                ("eearl_address", eearl),
                ("eearh_address", eregs.get("EEARH")),
                ("eedr_address", eregs.get("EEDR")),
                ("eecr_address", eregs.get("EECR")),
            ]:
                if av is not None and hd.get(fn) != av + io_bias:
                    findings["EEPROM_REG"].append(f"{dev_name} {fn}: hdr=0x{hd.get(fn, 0):X} atdf=0x{av + io_bias:X}")

        if get_scalar(txt, "sreg_address") == 0x5F:
            for fm in re.finditer(r"\.(\w+_address)\s*=\s*(0x[0-9A-Fa-f]+U?|\d+U?)", txt):
                val = parse_int(fm.group(2))
                if val is not None and 0 < val < 0x20:
                    findings["CLASSIC_ADDR_IN_GPR"].append(f"{dev_name}.{fm.group(1)}=0x{val:X}")

    return len(atdf_files), findings


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify VioAVR device headers against avr-pack ATDF files.")
    parser.add_argument(
        "--root",
        type=Path,
        default=Path(__file__).resolve().parent.parent,
        help="Path to VioAVR repository root (default: parent of tests/)",
    )
    args = parser.parse_args()

    total_packs, findings = verify_packs(args.root)
    total_issues = sum(len(v) for v in findings.values())
    if total_issues == 0:
        print(f"PASS: verified {total_packs} ATDF packs with 0 mismatches.")
        return 0

    print(f"FAIL: found {total_issues} mismatch(es) across {total_packs} ATDF packs:", file=sys.stderr)
    for category in sorted(findings.keys()):
        print(f"  [{category}] ({len(findings[category])}):", file=sys.stderr)
        for msg in findings[category][:20]:
            print(f"    - {msg}", file=sys.stderr)
        if len(findings[category]) > 20:
            print(f"    ... and {len(findings[category]) - 20} more", file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
