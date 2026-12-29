"""Validate aligned Mandarin syllables and derive their display spelling."""
import re
import unicodedata

# Standard written syllables. Rare interjections are explicit, not fallbacks.
SYLLABLES = frozenset("""
a ai an ang ao ba bai ban bang bao bei ben beng bi bian biao bie bin bing bo bu
ca cai can cang cao ce cen ceng cha chai chan chang chao che chen cheng chi
chong chou chu chua chuai chuan chuang chui chun chuo ci cong cou cu cuan cui cun cuo
da dai dan dang dao de dei den deng di dia dian diao die ding diu dong dou du
duan dui dun duo e ei en eng er ê fa fan fang fei fen feng fo fou fu
ga gai gan gang gao ge gei gen geng gong gou gu gua guai guan guang gui gun guo
ha hai han hang hao he hei hen heng hm hng hong hou hu hua huai huan huang hui hun huo
ji jia jian jiang jiao jie jin jing jiong jiu ju juan jue jun
ka kai kan kang kao ke kei ken keng kong kou ku kua kuai kuan kuang kui kun kuo
la lai lan lang lao le lei leng li lia lian liang liao lie lin ling liu lo long lou
lu luan lun luo lü lüe m ma mai man mang mao me mei men meng mi mian miao mie
min ming miu mo mou mu n na nai nan nang nao ne nei nen neng ng ni nian niang
niao nie nin ning niu nong nou nu nuan nuo nü nüe o ou
pa pai pan pang pao pei pen peng pi pian piao pie pin ping po pou pu
qi qia qian qiang qiao qie qin qing qiong qiu qu quan que qun
ran rang rao re ren reng ri rong rou ru rua ruan rui run ruo
sa sai san sang sao se sen seng sha shai shan shang shao she shei shen sheng shi shou
shu shua shuai shuan shuang shui shun shuo si song sou su suan sui sun suo
ta tai tan tang tao te teng ti tian tiao tie ting tong tou tu tuan tui tun tuo
wa wai wan wang wei wen weng wo wu
xi xia xian xiang xiao xie xin xing xiong xiu xu xuan xue xun
ya yan yang yao ye yi yin ying yo yong you yu yuan yue yun
za zai zan zang zao ze zei zen zeng zha zhai zhan zhang zhao zhe zhei zhen zheng zhi
zhong zhou zhu zhua zhuai zhuan zhuang zhui zhun zhuo zi zong zou zu zuan zui zun zuo
""".split())
MARKS = ("", "\u0304", "\u0301", "\u030c", "\u0300", "")
PUNCT = {"，": ",", "。": ".", "！": "!", "？": "?", "、": ",",
         "：": ":", "；": ";", ",": ",", ".": ".", "!": "!",
         "?": "?", ":": ":", ";": ";"}
ORDINAL_NUMERALS = {
    "一": "yi", "二": "er", "三": "san", "四": "si", "五": "wu", "六": "liu",
    "七": "qi", "八": "ba", "九": "jiu", "十": "shi", "百": "bai", "千": "qian",
    "万": "wan", "亿": "yi", "零": "ling",
}
TWO_DIGIT_NUMBER = re.compile(r"(?:[二三四五六七八九]?十[一二三四五六七八九]?)")
NUMERIC_CHARACTERS = ORDINAL_NUMERALS.keys() | {"〇"}


def is_han(char):
    # U+3007 is IDEOGRAPHIC NUMBER ZERO, not a CJK UNIFIED IDEOGRAPH.
    return char == "〇" or unicodedata.name(char, "").startswith("CJK UNIFIED IDEOGRAPH-")


def ordinal_tail(hanzi, start):
    end = start
    while end < len(hanzi) and hanzi[end] in ORDINAL_NUMERALS:
        end += 1
    if TWO_DIGIT_NUMBER.fullmatch(hanzi[start:end]):
        return end
    return start


def one_or_two(hanzi, previous, token):
    start, end = previous["start"], token["end"]
    return (hanzi[start:end] == "一二"
            and not (start and (hanzi[start - 1] == "第" or hanzi[start - 1] in NUMERIC_CHARACTERS))
            and not (end < len(hanzi) and hanzi[end] in NUMERIC_CHARACTERS)
            and (previous["base"], previous["tone"], token["base"], token["tone"]) == ("yi", 1, "er", 4))


def syllable_display(base, tone, erhua=False, capitalized=False):
    if type(base) is not str or base not in SYLLABLES:
        raise ValueError("invalid pinyin base")
    if type(tone) is not int or not 1 <= tone <= 5:
        raise ValueError("tone must be an integer in 1..5")
    if type(erhua) is not bool or type(capitalized) is not bool:
        raise ValueError("erhua and capitalized must be booleans")
    if erhua and base in {"er", "m", "n", "ng", "hm", "hng"}:
        raise ValueError("invalid erhua base")
    vowels = [i for i, ch in enumerate(base) if ch in "aeiouüê"]
    if "a" in base:
        i = base.index("a")
    elif "e" in base:
        i = base.index("e")
    elif "ou" in base:
        i = base.index("o")
    elif vowels:
        i = vowels[-1]
    else:
        i = next(i for i, ch in enumerate(base) if ch in "mn")
    marked = base[:i + 1] + MARKS[tone] + base[i + 1:] + ("r" if erhua else "")
    if capitalized:
        marked = marked[0].upper() + marked[1:]
    return unicodedata.normalize("NFC", marked)


def render_pinyin(hanzi, syllables, suffix):
    if not isinstance(syllables, list) or not syllables or type(suffix) is not str:
        raise ValueError("expected nonempty syllables and a pinyin suffix string")
    chunks = []
    cursor = 0
    previous = None
    ordinal_end = 0
    for token in syllables:
        if not isinstance(token, dict) or set(token) != {
            "base", "tone", "erhua", "capitalized", "start", "end", "before"
        }:
            raise ValueError("invalid pinyin syllable fields")
        start, end = token["start"], token["end"]
        if (type(start) is not int or type(end) is not int
                or not cursor <= start < end <= len(hanzi)):
            raise ValueError("pinyin source spans overlap or overrun")
        gap = hanzi[cursor:start]
        try:
            punctuation = "".join(PUNCT[c] for c in gap)
        except KeyError:
            raise ValueError("pinyin spans leave unmapped Hanzi or punctuation") from None
        base, erhua = token["base"], token["erhua"]
        displayed = syllable_display(base, token["tone"], erhua, token["capitalized"])
        span = hanzi[start:end]
        if not all(is_han(c) for c in span):
            raise ValueError("pinyin source spans must contain only Hanzi")
        if (erhua and (len(span) != 2 or not span.endswith("儿"))) or (not erhua and len(span) != 1):
            raise ValueError("source span must cover one Hanzi or a Hanzi plus written 儿")
        if span == "〇" and (base, token["tone"]) != ("ling", 2):
            raise ValueError("ideographic zero requires citation reading líng")
        before = token["before"]
        if punctuation:
            allowed = (punctuation + " ",)
        elif not chunks:
            allowed = ("",)
        elif (previous["base"] == "di" and previous["tone"] == 4
              and hanzi[previous["start"]:start] == "第"
              and ORDINAL_NUMERALS.get(span[0]) == base):
            # GB/T 16159–2012 §6.1.5.4 uses a hyphen after ordinal 第,
            # including when the numeral starts with a vowel.
            allowed = ("-",)
            ordinal_end = ordinal_tail(hanzi, start)
        elif start < ordinal_end:
            # §6.1.5.2 joins the digits of 11–99 within the ordinal.
            allowed = ("’",) if base[0] in "aoeê" else ("",)
        elif one_or_two(hanzi, previous, token):
            # §6.1.5.6 supports an explicit approximation (one or two).
            # The other supported separators still represent non-range uses.
            allowed = (" ", "’", "-")
        elif base[0] in "aoeê":
            allowed = (" ", "’")  # Within a word an explicit boundary is required.
        else:
            allowed = ("", " ", "-")
        if before not in allowed:
            raise ValueError("invalid pinyin word or syllable separator")
        chunks.extend((before, displayed))
        cursor = end
        previous = token
    try:
        expected_suffix = "".join(PUNCT[c] for c in hanzi[cursor:])
    except KeyError:
        raise ValueError("pinyin spans do not cover the full Hanzi text") from None
    if suffix != expected_suffix:
        raise ValueError("pinyin suffix does not match source punctuation")
    return "".join(chunks) + suffix
