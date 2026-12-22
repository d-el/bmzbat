"""Formatting and decoding helpers for terminal output and reports."""

import re
from .constants import (
    BMZ_ERROR_CODES,
    CLR_BAL,
    CLR_MAX,
    CLR_MIN,
    CLR_OK,
    CLR_RESET,
)

ANSI_ESCAPE_RE = re.compile(r"\x1b\[[0-9;]*m")


def strip_ansi(text: str) -> str:
    """Remove ANSI color escape sequences from a string."""
    return ANSI_ESCAPE_RE.sub("", text)


def get_error_name(code: int) -> str:
    """Return human-readable description for a BMZ event/error code."""
    return BMZ_ERROR_CODES.get(code, f"Event / Status (0x{code:02X})")


def format_ascii_or_hex(raw: bytes) -> str:
    """Format byte buffer as ASCII string with hex dump, or raw hex if binary."""
    if not raw:
        return "<unavailable>"
    trimmed = raw.rstrip(b"\x00\xff")
    if trimmed and all(32 <= b < 127 for b in trimmed):
        return f"'{trimmed.decode('ascii')}' [{raw.hex(' ').upper()}]"
    return f"[{raw.hex(' ').upper()}] ({len(raw)}B raw/BCD)"


def decode_bitmask_32(word: int, slot: int = 0) -> str:
    """Decode a 32-bit historical fault slot into named event descriptions."""
    if word == 0:
        return "none (0x00000000)"
    bits = []
    for b in range(32):
        if (word >> b) & 1:
            err_code = slot * 32 + b
            bits.append(f"bit{err_code} [{get_error_name(err_code)}]")
    return f"0x{word:08X} -> {', '.join(bits)}"


def decode_named_bits(word: int, bit_map: dict[int, str], width: int = 32) -> str:
    """Decode an integer bitmask using a bit-index-to-label dictionary."""
    if word == 0:
        return f"none (0x{0:0{width // 4}X})"
    items = []
    for b in range(width):
        if (word >> b) & 1:
            desc = bit_map.get(b, f"bit{b}")
            items.append(f"b{b}:{desc}")
    return f"0x{word:0{width // 4}X} -> {', '.join(items)}"


def _colorize_cell_token(token: str, mv: int, v_min: int, v_max: int, is_bal: bool, use_color: bool) -> str:
    if not use_color:
        return token
    if is_bal:
        return f"{CLR_BAL}{token}{CLR_RESET}"
    if mv == v_max and v_max > v_min:
        return f"{CLR_MAX}{token}{CLR_RESET}"
    if mv == v_min and v_max > v_min:
        return f"{CLR_MIN}{token}{CLR_RESET}"
    return f"{CLR_OK}{token}{CLR_RESET}"


def format_cells_grid(cells: list[tuple[int, int]], bal_mask: int, use_color: bool = True) -> list[str]:
    """Format 16S cells into two aligned 8-cell rows for diagnostic reports."""
    if not cells:
        return ["  Cells [mV]                : <none>"]
    vals = [mv for _, mv in cells]
    v_min, v_max = min(vals), max(vals)
    parts = []
    for sub, mv in cells:
        is_bal = bool((bal_mask >> sub) & 1)
        token = f"C{sub + 1:02d}:{mv}{'*' if is_bal else ' '}"
        parts.append(_colorize_cell_token(token, mv, v_min, v_max, is_bal, use_color))

    lines = ["  Cells [mV] (* = bal)      : " + "  ".join(parts[:8])]
    if len(parts) > 8:
        lines.append("                              " + "  ".join(parts[8:]))
    return lines


def format_cells_summary_block(cells: list[tuple[int, int]], bal_mask: int, use_color: bool = True) -> str:
    """Format pack summary header and two 8-cell rows for balancing monitor."""
    if not cells:
        return "  <no cells detected>"
    vals = [v for _, v in cells]
    v_min, v_max = min(vals), max(vals)
    parts = []
    for s, mv in cells:
        is_bal = bool((bal_mask >> s) & 1)
        tag = f"C{s + 1:02d}:{mv}{'*' if is_bal else ' '}"
        parts.append(_colorize_cell_token(tag, mv, v_min, v_max, is_bal, use_color))

    row1 = "  " + "  ".join(parts[:8])
    row2 = "  " + "  ".join(parts[8:]) if len(parts) > 8 else ""
    summary = (
        f"  Pack: {sum(vals) / 1000:.3f} V | Min={v_min} mV | Max={v_max} mV | "
        f"Delta={v_max - v_min} mV | BalMask=0x{bal_mask:04X}"
    )
    return "\n".join(line for line in (summary, row1, row2) if line)


def format_cells_inline(values: tuple[int, ...], bal_mask: int, use_color: bool = True) -> str:
    """Format compact single-line tuple of cell voltages for TPDO stream monitor."""
    if not values:
        return "()"
    v_min, v_max = min(values), max(values)
    parts = []
    for idx, mv in enumerate(values):
        is_bal = bool((bal_mask >> idx) & 1)
        label = f"{mv}{'*' if is_bal else ''}"
        parts.append(_colorize_cell_token(label, mv, v_min, v_max, is_bal, use_color))
    return "(" + ", ".join(parts) + ")"
