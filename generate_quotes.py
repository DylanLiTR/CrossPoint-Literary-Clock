import os
import re
import csv
from PIL import Image, ImageDraw, ImageFont

# Matches <br>, <br/>, <br />, <BR/>, etc. -> becomes a real line break
BR_TAG_RE = re.compile(r"<br\s*/?>", re.IGNORECASE)
# Matches an opening <time> / <time/> tag
TIME_OPEN_RE = re.compile(r"<time\s*/?>", re.IGNORECASE)
# Matches a closing </time> tag
TIME_CLOSE_RE = re.compile(r"</time\s*>", re.IGNORECASE)
# Catch-all for any other stray angle-bracket tag (safety net for future data)
GENERIC_TAG_RE = re.compile(r"<[^>]+>")

WIDTH = 480    # 960
HEIGHT = 800   # 1600
OUTPUT_DIR = "sleep"  # Matches SD card root /sleep/ folder

_QUOTE_SIZE = 24    # 48
_META_SIZE = 18     # 36

# Layout constants (all scaled)
MARGIN = 36 
LINE_HEIGHT = 34 
ATTR_LINE_HEIGHT = 26 
TOP_PAD = 40 
BOTTOM_PAD = 20 

# Compute max lines that fit on screen (quote area only, leaving room for
# attribution at bottom)
_ATTR_RESERVED = 2 * ATTR_LINE_HEIGHT + BOTTOM_PAD + MARGIN
_MIN_START_Y = MARGIN + TOP_PAD
MAX_QUOTE_HEIGHT = HEIGHT - _MIN_START_Y - _ATTR_RESERVED
MAX_LINES = MAX_QUOTE_HEIGHT // LINE_HEIGHT

# Load fonts with graceful fallbacks (regular + bold + italic variants)
_FONT_PATHS = {
    "regular": [
        "/System/Library/Fonts/Supplemental/Georgia.ttf",
        "Georgia.ttf",
        "DejaVuSerif.ttf",
    ],
    "bold": [
        "/System/Library/Fonts/Supplemental/Georgia Bold.ttf",
        "Georgia Bold.ttf",
        "DejaVuSerif-Bold.ttf",
    ],
    "italic": [
        "/System/Library/Fonts/Supplemental/Georgia Italic.ttf",
        "Georgia Italic.ttf",
        "DejaVuSerif-Italic.ttf",
    ],
}


def _load_font(variant, size):
    """Try loading font paths in order; fall back to default."""
    for path in _FONT_PATHS[variant]:
        try:
            return ImageFont.truetype(path, size)
        except (IOError, OSError):
            continue
    return ImageFont.load_default()


QUOTE_FONT = _load_font("regular", _QUOTE_SIZE)
QUOTE_FONT_BOLD = _load_font("bold", _QUOTE_SIZE)
QUOTE_FONT_ITALIC = _load_font("italic", _QUOTE_SIZE)
META_FONT = _load_font("regular", _META_SIZE)

MAX_CHAR_WIDTH = 28  # Characters per line at current resolution


# ---------------------------------------------------------------------------
# Unicode Mathematical Italic / Bold-Italic detection & normalization
# ---------------------------------------------------------------------------

_MATH_ITALIC_RANGES = [
    (0x1D434, 0x1D44D, ord("A")),   # Math Italic Capital A-Z
    (0x1D44E, 0x1D467, ord("a")),   # Math Italic Small a-z
    (0x1D468, 0x1D481, ord("A")),   # Math Bold Italic Capital A-Z
    (0x1D482, 0x1D49B, ord("a")),   # Math Bold Italic Small a-z
    (0x1D608, 0x1D621, ord("A")),   # Math Sans-Serif Italic Capital A-Z
    (0x1D622, 0x1D63B, ord("a")),   # Math Sans-Serif Italic Small a-z
    (0x1D63C, 0x1D655, ord("A")),   # Math Sans-Serif Bold Italic Capital A-Z
    (0x1D656, 0x1D66F, ord("a")),   # Math Sans-Serif Bold Italic Small a-z
]


def _is_math_italic(cp):
    """Return the ASCII base char if cp is a mathematical italic codepoint, else None."""
    for start, end, base in _MATH_ITALIC_RANGES:
        if start <= cp <= end:
            return chr(base + (cp - start))
    return None


def normalize_math_italics(text):
    """
    Replace Unicode mathematical italic characters with plain ASCII equivalents
    and return (normalized_text, italic_spans).
    """
    out = []
    italic_spans = []
    in_italic = False
    italic_start = 0

    for ch in text:
        cp = ord(ch)
        replacement = _is_math_italic(cp)
        if replacement:
            if not in_italic:
                italic_start = len(out)
                in_italic = True
            out.append(replacement)
        else:
            if in_italic:
                italic_spans.append((italic_start, len(out)))
                in_italic = False
            out.append(ch)

    if in_italic:
        italic_spans.append((italic_start, len(out)))

    return "".join(out), italic_spans


# ---------------------------------------------------------------------------
# Style enum for word rendering
# ---------------------------------------------------------------------------
STYLE_REGULAR = 0
STYLE_BOLD = 1
STYLE_ITALIC = 2


def clean_quote_and_get_styled_spans(quote):
    """
    Normalize a raw quote string for display, determine bold spans from
    <time>...</time> markers, and detect italic spans from mathematical
    Unicode characters.

    Returns (cleaned_quote, bold_spans, italic_spans).
    """
    quote = quote.replace("\\n", "\n")

    cleaned_chars = []
    forced_spans = []
    bold_start = None
    i, n = 0, len(quote)
    while i < n:
        m = BR_TAG_RE.match(quote, i)
        if m:
            cleaned_chars.append("\n")
            i = m.end()
            continue
        m = TIME_OPEN_RE.match(quote, i)
        if m:
            bold_start = len(cleaned_chars)
            i = m.end()
            continue
        m = TIME_CLOSE_RE.match(quote, i)
        if m:
            if bold_start is not None:
                forced_spans.append((bold_start, len(cleaned_chars)))
                bold_start = None
            i = m.end()
            continue
        m = GENERIC_TAG_RE.match(quote, i)
        if m:
            i = m.end()
            continue
        cleaned_chars.append(quote[i])
        i += 1

    cleaned = "".join(cleaned_chars)
    cleaned, italic_spans = normalize_math_italics(cleaned)

    return cleaned, forced_spans, italic_spans


def wrap_paragraph(paragraph, bold_spans, italic_spans, width=MAX_CHAR_WIDTH):
    """
    Greedy word-wrap a paragraph while tagging which words should be bold or
    italic based on character-offset spans.

    Returns a list of lines, where each line is a list of (word, style) tuples.
    """
    words = paragraph.split()
    if not words:
        return []

    styles = [STYLE_REGULAR] * len(words)
    pos = 0
    for i, w in enumerate(words):
        w_start = pos
        w_end = pos + len(w)
        for start_idx, end_idx in bold_spans:
            if w_start < end_idx and w_end > start_idx:
                styles[i] = STYLE_BOLD
                break
        if styles[i] == STYLE_REGULAR:
            for start_idx, end_idx in italic_spans:
                if w_start < end_idx and w_end > start_idx:
                    styles[i] = STYLE_ITALIC
                    break
        pos = w_end + 1

    lines = []
    current_line = []
    current_len = 0
    for w, s in zip(words, styles):
        wl = len(w)
        candidate_len = wl if current_len == 0 else current_len + 1 + wl
        if candidate_len > width and current_line:
            lines.append(current_line)
            current_line = [(w, s)]
            current_len = wl
        else:
            current_line.append((w, s))
            current_len = candidate_len
    if current_line:
        lines.append(current_line)

    return lines


def find_phrase_span(paragraph, phrase):
    """Case-insensitive substring search for `phrase` within `paragraph`.
    Returns a single-item list of (start, end), or [] if not found."""
    if not phrase:
        return []
    idx = paragraph.lower().find(phrase.strip().lower())
    if idx == -1:
        return []
    return [(idx, idx + len(phrase.strip()))]


def _count_wrapped_lines(text, width=MAX_CHAR_WIDTH):
    """Count how many wrapped lines a text would produce (quick estimate)."""
    total = 0
    for paragraph in text.split("\n"):
        words = paragraph.split()
        if not words:
            total += 1  # blank line between paragraphs
            continue
        current_len = 0
        lines = 0
        for w in words:
            wl = len(w)
            candidate_len = wl if current_len == 0 else current_len + 1 + wl
            if candidate_len > width and current_len > 0:
                lines += 1
                current_len = wl
            else:
                current_len = candidate_len
        if current_len > 0:
            lines += 1
        total += lines
    return total


# ---------------------------------------------------------------------------
# Overflow trimming: remove sentences that don't contain the time phrase
# ---------------------------------------------------------------------------

# Sentence boundary regex: split on . ! ? followed by space or end, or on
# explicit newlines (which represent <br> tags / paragraph breaks).
_SENTENCE_RE = re.compile(r'(?<=[.!?…"])\s+|\n')


def trim_quote_to_fit(quote, time_phrase, max_lines=MAX_LINES):
    """
    If `quote` would overflow `max_lines` when word-wrapped, iteratively remove
    sentences that do NOT contain `time_phrase`, preferring to remove sentences
    farthest from the time-bearing sentence. Returns the (possibly trimmed) quote.

    The time phrase is never removed. If a single sentence containing the time
    still overflows, it is returned as-is (we don't truncate mid-sentence).
    """
    if _count_wrapped_lines(quote) <= max_lines:
        return quote

    # Split into sentences
    sentences = _SENTENCE_RE.split(quote)
    sentences = [s.strip() for s in sentences if s.strip()]

    if len(sentences) <= 1:
        return quote  # single sentence, can't trim further

    # Find which sentence(s) contain the time phrase
    time_lower = time_phrase.lower().strip()
    time_indices = set()
    for i, sent in enumerate(sentences):
        if time_lower and time_lower in sent.lower():
            time_indices.add(i)

    # If no sentence explicitly contains the time phrase, keep all (don't trim
    # blindly — the time reference might be implicit)
    if not time_indices:
        return quote

    # Removable sentences: those not containing the time phrase
    removable = [i for i in range(len(sentences)) if i not in time_indices]

    # Sort removable by distance from the nearest time-sentence (farthest first)
    def distance_from_time(idx):
        return min(abs(idx - ti) for ti in time_indices)

    removable.sort(key=distance_from_time, reverse=True)

    # Iteratively remove until it fits
    kept = set(range(len(sentences)))
    for idx in removable:
        kept.discard(idx)
        trimmed = " ".join(sentences[i] for i in sorted(kept))
        if _count_wrapped_lines(trimmed) <= max_lines:
            return trimmed

    # If we removed everything removable and it still overflows, return what's
    # left (the time-bearing sentences). We add an ellipsis to signal trimming.
    result = " ".join(sentences[i] for i in sorted(kept))
    return result


def _font_for_style(style):
    """Return the appropriate font object for a given style constant."""
    if style == STYLE_BOLD:
        return QUOTE_FONT_BOLD
    elif style == STYLE_ITALIC:
        return QUOTE_FONT_ITALIC
    return QUOTE_FONT


def draw_mixed_line(draw, line_words, y, fill):
    """Draw a line of (word, style) tuples, centered horizontally."""
    space_width = draw.textlength(" ", font=QUOTE_FONT)

    widths = []
    for word, style in line_words:
        font = _font_for_style(style)
        widths.append(draw.textlength(word, font=font))

    total_width = sum(widths) + space_width * (len(line_words) - 1)
    x = (WIDTH - total_width) // 2

    for (word, style), w_width in zip(line_words, widths):
        font = _font_for_style(style)
        draw.text((x, y), word, fill=fill, font=font)
        x += w_width + space_width


def render_quote_bmp(time_str, time_phrase, quote, title, author, output_path):
    """Render a single quote to a 1-bit BMP file."""
    img = Image.new("RGB", (WIDTH, HEIGHT), (255, 255, 255))
    draw = ImageDraw.Draw(img)

    # Normalize markup and extract bold/italic spans
    quote, forced_bold_spans, italic_spans = clean_quote_and_get_styled_spans(quote)
    time_phrase_clean = GENERIC_TAG_RE.sub("", time_phrase or "").strip()

    # Trim quote if it would overflow the screen
    quote = trim_quote_to_fit(quote, time_phrase_clean)

    # Re-extract italic spans after potential trimming (bold spans from <time>
    # tags won't survive trimming, but the time phrase bold is re-detected below)
    quote, italic_spans = normalize_math_italics(quote)

    # Determine effective wrap width: if the trimmed quote still overflows at
    # the default width (e.g. a single very long sentence), widen progressively
    # until it fits. This keeps font size unchanged while using more horizontal
    # space — still very readable at 960px.
    effective_width = MAX_CHAR_WIDTH
    while _count_wrapped_lines(quote, effective_width) > MAX_LINES and effective_width < 38:
        effective_width += 1

    # Wrap the quote text, tracking which words belong to bold/italic spans
    wrapped_lines = []
    offset = 0
    for paragraph in quote.split("\n"):
        para_end = offset + len(paragraph)

        # For bold: use find_phrase_span since forced spans from <time> tags
        # may no longer be valid after trimming
        para_bold = find_phrase_span(paragraph, time_phrase_clean)

        # Italic spans for this paragraph
        para_italic = [
            (max(0, s - offset), min(len(paragraph), e - offset))
            for s, e in italic_spans
            if s < para_end and e > offset
        ]

        wrapped_lines.extend(
            wrap_paragraph(paragraph, para_bold, para_italic, width=effective_width)
        )
        offset = para_end + 1

    # Calculate layout coordinates
    total_quote_height = len(wrapped_lines) * LINE_HEIGHT
    start_y = max(MARGIN + TOP_PAD, (HEIGHT - 160  - total_quote_height) // 2)

    # Draw centered quote text
    y = start_y
    for line_words in wrapped_lines:
        draw_mixed_line(draw, line_words, y, (0, 0, 0))
        y += LINE_HEIGHT

    # Format author and title attribution
    attribution = f"\u2014 {author}, {title}".strip(" ,")
    attr_wrapped = []
    attr_wrap_width = max(32, effective_width)
    for line_words in wrap_paragraph(attribution, [], [], width=attr_wrap_width):
        attr_wrapped.append(" ".join(w for w, _ in line_words))
    attr_y = HEIGHT - MARGIN - (len(attr_wrapped) * ATTR_LINE_HEIGHT) - BOTTOM_PAD
    for line in attr_wrapped:
        bbox = draw.textbbox((0, 0), line, font=META_FONT)
        attr_w = bbox[2] - bbox[0]
        x = WIDTH - MARGIN - attr_w
        draw.text((x, attr_y), line, fill=(60, 60, 60), font=META_FONT)
        attr_y += ATTR_LINE_HEIGHT

    # Convert to 1-bit black & white
    img = img.convert("1", dither=Image.NONE)
    img.save(output_path, "BMP")


def main():
    os.makedirs(OUTPUT_DIR, exist_ok=True)
    csv_file = "litclock_annotated.csv"
    if not os.path.exists(csv_file):
        print(f"Error: '{csv_file}' not found. Place it in this directory.")
        return

    print(f"Rendering {WIDTH}x{HEIGHT} BMPs for CrossPoint...")
    with open(csv_file, mode="r", encoding="utf-8-sig") as f:
        sample = f.read(2048)
        f.seek(0)
        delimiter = "|" if "|" in sample else (";" if ";" in sample else ",")
        reader = csv.reader(f, delimiter=delimiter, quoting=csv.QUOTE_NONE)

        counts = {}
        times_present = set()
        total_written = 0
        for row in reader:
            if not row or len(row) < 4:
                continue

            time_raw = row[0].strip()
            if len(row) >= 5:
                time_phrase = row[1].strip()
                quote = row[2].strip()
                title = row[3].strip()
                author = row[4].strip()
            else:
                time_phrase = time_raw
                quote = row[1].strip()
                title = row[2].strip()
                author = row[3].strip()

            times_present.add(time_raw)
            clean_time = time_raw.replace(":", "_")
            index = counts.get(clean_time, 0)
            counts[clean_time] = index + 1

            suffix = "" if index == 0 else f"_{index}"
            output_file = os.path.join(OUTPUT_DIR, f"{clean_time}{suffix}.bmp")
            render_quote_bmp(time_raw, time_phrase, quote, title, author, output_file)
            total_written += 1

    # Generate images for any missing times (all 1440 minutes of the day)
    missing_generated = 0
    for h in range(24):
        for m in range(60):
            time_str = f"{h:02d}:{m:02d}"
            if time_str not in times_present:
                clean_time = time_str.replace(":", "_")
                index = counts.get(clean_time, 0)
                counts[clean_time] = index + 1
                suffix = "" if index == 0 else f"_{index}"
                output_file = os.path.join(OUTPUT_DIR, f"{clean_time}{suffix}.bmp")

                quote = f"\"It is {time_str},\" Dylan said matter-of-factly."
                render_quote_bmp(
                    time_str, time_str, quote, "Missing Times", "Dylan Li", output_file
                )
                missing_generated += 1
                total_written += 1

    print(
        f"Successfully generated {total_written} BMP files "
        f"({len(counts)} unique timestamps) in ./{OUTPUT_DIR}/"
    )
    if missing_generated:
        print(f"  ({missing_generated} missing times filled with default quote)")


if __name__ == "__main__":
    main()
