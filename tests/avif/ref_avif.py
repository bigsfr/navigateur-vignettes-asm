#!/usr/bin/env python3
"""Parseur de reference AVIF (conteneur ISOBMFF + OBU AV1, phase 1).

Oracle independant pour le harnais asm (avif.inc) : meme contrat de sortie
(champs compares par test_avif.py), implementation Python separee.
Erreurs : leve AvifError(code) avec les memes codes que l'asm.
 0 ok, 1 arguments/trop court, 2 ftyp/brand, 3 bornes de boites,
 4 meta absent, 5 item primaire absent, 6 iloc, 7 extents non contigus/
 externes, 8 av1C/ispe invalide, 9 en-tete OBU/LEB128, 10 sequence header,
 11 frame header, 12 tile group, 13 trailing bits/alignement,
 14 non supporte (construction_method 2)
"""
import struct

class AvifError(Exception):
    def __init__(self, code):
        super().__init__(code)
        self.code = code

def u16(b, o): return struct.unpack_from(">H", b, o)[0]
def u32(b, o): return struct.unpack_from(">I", b, o)[0]
def u64(b, o): return struct.unpack_from(">Q", b, o)[0]
def fcc(b, o): return bytes(b[o:o+4])

class BR:
    """Lecteur de bits MSB-first borne."""
    def __init__(self, data, start=0, end=None):
        self.d = data; self.pos = start * 8
        self.end = (len(data) if end is None else end) * 8
        self.err = 0
    def f(self, n):
        if n == 0:
            return 0
        if self.pos + n > self.end:
            self.err = 1
            self.pos = self.end
            return 0
        v = 0
        for _ in range(n):
            byte = self.d[self.pos >> 3]
            v = (v << 1) | ((byte >> (7 - (self.pos & 7))) & 1)
            self.pos += 1
        return v
    def su(self, n):
        v = self.f(n)
        if v & (1 << (n - 1)):
            v -= 1 << n
        return v
    def ns(self, n):
        if n <= 1:
            return 0
        w = n.bit_length()  # FloorLog2(n)+1
        m = (1 << w) - n
        v = self.f(w - 1)
        if v < m:
            return v
        return (v << 1) - m + self.f(1)
    def uvlc(self):
        lz = 0
        while True:
            if lz >= 32:
                self.err = 1
                return 0
            if self.f(1):
                break
            lz += 1
            if self.err:
                return 0
        if lz == 0:
            return 0
        return (1 << lz) - 1 + self.f(lz)
    def leb128(self):
        # suppose aligne octet
        if self.pos & 7:
            self.err = 1
            return 0
        v = 0
        for i in range(8):
            byte = self.f(8)
            if self.err:
                return 0
            v |= (byte & 0x7F) << (i * 7)
            if not (byte & 0x80):
                if v > 0xFFFFFFFF:
                    self.err = 1
                    return 0
                return v
        self.err = 1  # 8e octet avec bit de continuation
        return 0
    def byte_align(self):
        while self.pos & 7:
            if self.f(1) != 0:
                self.err = 1
        return not self.err
    def trailing(self):
        # un bit a 1 puis des zeros jusqu'a la fin du payload
        if self.pos >= self.end:
            self.err = 1
            return False
        if self.f(1) != 1:
            self.err = 1
            return False
        while self.pos < self.end:
            if self.f(1) != 0:
                self.err = 1
                return False
        return True

def iter_boxes(data, start, end, err=3):
    """Genere (type, box_start, payload_start, box_end). Bornes strictes."""
    pos = start
    count = 0
    while pos < end:
        count += 1
        if count > 4096:
            raise AvifError(err)
        if end - pos < 8:
            return  # v27 : padding final <8 octets tolere
        size = u32(data, pos)
        typ = fcc(data, pos + 4)
        hdr = 8
        if size == 1:
            if end - pos < 16:
                raise AvifError(err)
            size = u64(data, pos + 8)
            hdr = 16
        elif size == 0:
            size = end - pos
        if size < hdr or pos + size > end:
            raise AvifError(err)
        yield typ, pos, pos + hdr, pos + size
        pos += size

def tile_log2(blk, target):
    k = 0
    while (blk << k) < target:
        k += 1
    return k

class Parser:
    def __init__(self, data):
        self.d = data
        self.r = dict(
            status=0, major_brand=0, width=0, height=0, depth=0, chroma=0,
            seq_profile=0, seq_level=0, seq_tier=0, primary_item_id=0,
            item_type=0, extent_count=0, item_off=0, item_len=0,
            alpha_item_id=0, construction=0, obu_count=0, obu_mask=0,
            seq_seen=0, frame_seen=0, frame_w=0, frame_h=0, render_w=0,
            render_h=0, upscaled_w=0, superres_denom=8, tile_cols=0,
            tile_rows=0, tile_cols_log2=0, tile_rows_log2=0,
            ctx_update_tile_id=0, tile_size_bytes=1, show_frame=0,
            frame_type=0, allow_sct=0, force_int_mv=0, subsx=1, subsy=1,
            mono=0, cp=2, tc=2, mc=2, full_range=0, csp=0, still=0,
            reduced=0, frame_id_present=0, max_frame_w=0, max_frame_h=0,
            frame_w_bits=0, frame_h_bits=0, frame_size_override=0,
            show_existing=0, base_q=0, coded_lossless=0, all_lossless=0,
            allow_intrabc=0, disable_cdf=0, primary_ref=7,
            refresh_flags=0, order_hint=0, error_resilient=0,
            uniform_tiles=0, use128=0, enable_cdef=0, enable_restoration=0,
            enable_filter_intra=0, enable_intra_edge_filter=0, lf_levels=[0,0,0,0], cdef_strengths=[], cdef_bits=0, cdef_damping=3,
            lf_sharpness=0, lf_delta_enabled=0, lf_delta_update=0,
            lf_ref_deltas=[1,0,0,0,-1,0,-1,-1], lf_mode_deltas=[0,0],
            delta_q_res=0, delta_lf_present=0, delta_lf_res=0,
            delta_lf_multi=0, lr_type=[0,0,0], uses_lr=0,
            lr_unit_shift=0, lr_uv_shift=0, lr_unit_size=[64,64,64],
            enable_superres=0, film_grain_present=0, apply_grain=0,
            grain=None,
            seg_enabled=0, delta_q_present=0, tx_mode=0, reference_select=0,
            skip_mode_present=0, allow_warped=0, reduced_tx_set=0,
            num_planes=3, separate_uv=0, order_hint_bits=0,
            enable_order_hint=0, enable_warped_seq=0, seq_force_sct=2,
            seq_force_imv=2, ispe_w=0, ispe_h=0, alpha_off=0, alpha_len=0,
            alpha_extents=0, has_av1c=0, has_ispe=0, colr_type=0,
            pixi_depth=0, tile_start=0, tile_end=0, tiles_located=0,
            header_bytes_frame=0, tg_off=0, tg_len=0,
            alpha_ispe_w=0, alpha_ispe_h=0, frame_non_intra=0,
            av1c_depth=0, av1c_chroma=0, handler=0, item_count=0,
            prop_count=0, tiles_total=0,
        )
        self.tiles = []          # (off, len) relatifs aux donnees de l'item
        self.mi_col_starts = []
        self.mi_row_starts = []
        self.items = {}          # id -> type (fourcc int)
        self.props = []          # (type, payload_off, payload_len)
        self.seq = None          # dict sequence header
        self.idat = None         # (off, len) payload
        self.alpha_type_ok = 0

    # ---------- conteneur ----------
    def parse(self):
        d, r = self.d, self.r
        if len(d) < 16:
            raise AvifError(1)
        boxes = list(iter_boxes(d, 0, len(d)))
        if not boxes or boxes[0][0] != b'ftyp':
            raise AvifError(2)
        _, _, ps, pe = boxes[0]
        if pe - ps < 8 or (pe - ps) % 4:
            raise AvifError(2)
        major = fcc(d, ps)
        r['major_brand'] = struct.unpack(">I", major)[0]
        brands = [major] + [fcc(d, ps + 8 + 4 * i)
                             for i in range((pe - ps - 8) // 4)]
        if b'avif' not in brands and b'avis' not in brands:
            raise AvifError(2)
        meta = None
        for typ, bs, ps, pe in boxes:
            if typ == b'meta':
                meta = (ps, pe)
                break
        if meta is None:
            raise AvifError(4)
        ps, pe = meta
        if pe - ps < 4:
            raise AvifError(3)
        children = {}
        for typ, bs, cps, cpe in iter_boxes(d, ps + 4, pe):
            children.setdefault(typ, []).append((cps, cpe))
        # hdlr
        if b'hdlr' in children:
            cps, cpe = children[b'hdlr'][0]
            if cpe - cps >= 12:
                r['handler'] = u32(d, cps + 8)
        # pitm
        if b'pitm' in children:
            cps, cpe = children[b'pitm'][0]
            if cpe - cps < 4:
                raise AvifError(5)
            ver = d[cps]
            if ver == 0:
                if cpe - cps < 6:
                    raise AvifError(5)
                r['primary_item_id'] = u16(d, cps + 4)
            else:
                if cpe - cps < 8:
                    raise AvifError(5)
                r['primary_item_id'] = u32(d, cps + 4)
        # iinf / infe
        if b'iinf' in children:
            self.parse_iinf(*children[b'iinf'][0])
        # iref (alpha : auxl depuis l'item alpha vers le primaire)
        if b'iref' in children:
            self.parse_iref(*children[b'iref'][0])
        # idat
        if b'idat' in children:
            cps, cpe = children[b'idat'][0]
            self.idat = (cps, cpe - cps)
        # primaire par defaut : premier item av01
        if not r['primary_item_id']:
            for iid in sorted(self.items):
                if self.items[iid] == b'av01':
                    r['primary_item_id'] = iid
                    break
        if not r['primary_item_id']:
            raise AvifError(5)
        r['item_type'] = struct.unpack(
            ">I", self.items.get(r['primary_item_id'], b'\0\0\0\0'))[0]
        # iloc
        if b'iloc' not in children:
            raise AvifError(6)
        self.parse_iloc(*children[b'iloc'][0])
        # iprp / ipco / ipma
        if b'iprp' in children:
            self.parse_iprp(*children[b'iprp'][0])
        # dimensions / profondeur / chroma : ispe + av1C, seq ecrase ensuite
        r['width'] = r['ispe_w']
        r['height'] = r['ispe_h']
        if r['has_av1c']:
            r['depth'] = r['av1c_depth']
            r['chroma'] = r['av1c_chroma']
        # OBU de l'item primaire
        item = d[r['item_off']:r['item_off'] + r['item_len']]
        self.parse_obus(item)
        if not r['width']:
            r['width'] = r['frame_w'] or r['max_frame_w']
            r['height'] = r['frame_h'] or r['max_frame_h']
        return r

    def parse_iinf(self, ps, pe):
        d = self.d
        if pe - ps < 6:
            raise AvifError(3)
        ver = d[ps]
        if ver == 0:
            cnt = u16(d, ps + 4); pos = ps + 6
        else:
            if pe - ps < 8:
                raise AvifError(3)
            cnt = u32(d, ps + 4); pos = ps + 8
        n = 0
        for typ, bs, cps, cpe in iter_boxes(d, pos, pe):
            if typ != b'infe':
                continue
            n += 1
            if cpe - cps < 4:
                raise AvifError(3)
            iver = d[cps]
            if iver >= 2:
                if iver == 2:
                    if cpe - cps < 12:
                        raise AvifError(3)
                    iid = u16(d, cps + 4)
                    itype = fcc(d, cps + 8)
                else:
                    if cpe - cps < 14:
                        raise AvifError(3)
                    iid = u32(d, cps + 4)
                    itype = fcc(d, cps + 10)
                if len(self.items) < 64:
                    self.items[iid] = itype
            else:
                if cpe - cps < 8:
                    raise AvifError(3)
                iid = u16(d, cps + 4)
                if len(self.items) < 64:
                    self.items.setdefault(iid, b'\0\0\0\0')
        self.r['item_count'] = n
        if cnt != n and cnt > 4096:
            raise AvifError(3)

    def parse_iref(self, ps, pe):
        d, r = self.d, self.r
        if pe - ps < 4:
            raise AvifError(3)
        ver = d[ps]
        for typ, bs, cps, cpe in iter_boxes(d, ps + 4, pe):
            pos = cps
            if ver == 0:
                if cpe - pos < 4:
                    raise AvifError(3)
                from_id = u16(d, pos); pos += 2
            else:
                if cpe - pos < 6:
                    raise AvifError(3)
                from_id = u32(d, pos); pos += 4
            ref_cnt = u16(d, pos); pos += 2
            for _ in range(ref_cnt):
                if ver == 0:
                    if cpe - pos < 2:
                        raise AvifError(3)
                    to_id = u16(d, pos); pos += 2
                else:
                    if cpe - pos < 4:
                        raise AvifError(3)
                    to_id = u32(d, pos); pos += 4
                if typ == b'auxl' and to_id == r['primary_item_id']:
                    r['alpha_item_id'] = from_id

    def read_be(self, pos, n, end):
        if pos + n > end:
            raise AvifError(6)
        v = 0
        for i in range(n):
            v = (v << 8) | self.d[pos + i]
        return v

    def parse_iloc(self, ps, pe):
        d, r = self.d, self.r
        if pe - ps < 6:
            raise AvifError(6)
        ver = d[ps]
        if ver > 2:
            raise AvifError(6)
        b0, b1 = d[ps + 4], d[ps + 5]
        offset_size, length_size = b0 >> 4, b0 & 15
        base_size, index_size = b1 >> 4, b1 & 15
        if offset_size > 8 or length_size > 8 or base_size > 8 or index_size > 8:
            raise AvifError(6)
        pos = ps + 6
        if ver < 2:
            if pe - pos < 2:
                raise AvifError(6)
            item_cnt = u16(d, pos); pos += 2
        else:
            if pe - pos < 4:
                raise AvifError(6)
            item_cnt = u32(d, pos); pos += 4
        if item_cnt > 4096:
            raise AvifError(6)
        for _ in range(item_cnt):
            if ver < 2:
                if pe - pos < 2:
                    raise AvifError(6)
                iid = u16(d, pos); pos += 2
            else:
                if pe - pos < 4:
                    raise AvifError(6)
                iid = u32(d, pos); pos += 4
            construction = 0
            if ver in (1, 2):
                if pe - pos < 2:
                    raise AvifError(6)
                construction = u16(d, pos) & 0xF
                pos += 2
            if pe - pos < 2:
                raise AvifError(6)
            dref = u16(d, pos); pos += 2
            base = self.read_be(pos, base_size, pe); pos += base_size
            if pe - pos < 2:
                raise AvifError(6)
            ext_cnt = u16(d, pos); pos += 2
            if ext_cnt > 1024:
                raise AvifError(6)
            extents = []
            for _ in range(ext_cnt):
                if ver in (1, 2) and index_size:
                    self.read_be(pos, index_size, pe); pos += index_size
                eoff = self.read_be(pos, offset_size, pe); pos += offset_size
                elen = self.read_be(pos, length_size, pe); pos += length_size
                extents.append((eoff, elen))
            if iid not in (r['primary_item_id'], r['alpha_item_id']):
                continue
            if dref != 0:
                raise AvifError(7)
            if construction == 2:
                raise AvifError(14)
            if construction not in (0, 1):
                raise AvifError(14)
            if construction == 1 and self.idat is None:
                raise AvifError(6)
            if not extents:
                raise AvifError(6)
            # resolution + contiguite
            resolved = []
            for eoff, elen in extents:
                off = base + eoff
                if construction == 1:
                    limit = self.idat[1]
                    if off > limit:
                        raise AvifError(6)
                    if elen == 0:
                        elen = limit - off
                    if off + elen > limit:
                        raise AvifError(6)
                    resolved.append((self.idat[0] + off, elen))
                else:
                    if off > len(d):
                        raise AvifError(6)
                    if elen == 0:
                        elen = len(d) - off
                    if off + elen > len(d):
                        raise AvifError(6)
                    resolved.append((off, elen))
            total = resolved[0][1]
            for i in range(1, len(resolved)):
                if resolved[i][0] != resolved[i - 1][0] + resolved[i - 1][1]:
                    raise AvifError(7)
                total += resolved[i][1]
            if iid == r['primary_item_id']:
                r['item_off'], r['item_len'] = resolved[0][0], total
                r['extent_count'] = len(resolved)
                r['construction'] = construction
            else:
                r['alpha_off'], r['alpha_len'] = resolved[0][0], total
                r['alpha_extents'] = len(resolved)
        if not r['item_len']:
            raise AvifError(6)

    def parse_iprp(self, ps, pe):
        d, r = self.d, self.r
        ipco = ipma = None
        for typ, bs, cps, cpe in iter_boxes(d, ps, pe):
            if typ == b'ipco':
                ipco = (cps, cpe)
            elif typ == b'ipma':
                ipma = (cps, cpe)
        if ipco:
            for typ, bs, cps, cpe in iter_boxes(d, ipco[0], ipco[1]):
                if len(self.props) < 32:
                    self.props.append((typ, cps, cpe - cps))
            r['prop_count'] = len(self.props)
        # associations : primaire et alpha ; repli = premiere ispe/av1C
        assoc = {r['primary_item_id']: [], r['alpha_item_id']: []}
        if ipma:
            cps, cpe = ipma
            if cpe - cps < 8:
                raise AvifError(3)
            ver, flags = d[cps], u32(d, cps) & 0xFFFFFF
            entry_cnt = u32(d, cps + 4)
            if entry_cnt > 4096:
                raise AvifError(3)
            pos = cps + 8
            for _ in range(entry_cnt):
                if ver < 1:
                    if cpe - pos < 3:
                        raise AvifError(3)
                    iid = u16(d, pos); pos += 2
                else:
                    if cpe - pos < 5:
                        raise AvifError(3)
                    iid = u32(d, pos); pos += 4
                acnt = d[pos]; pos += 1
                idxs = []
                for _ in range(acnt):
                    if flags & 1:
                        if cpe - pos < 2:
                            raise AvifError(3)
                        idxs.append(u16(d, pos) & 0x7FFF); pos += 2
                    else:
                        if cpe - pos < 1:
                            raise AvifError(3)
                        idxs.append(d[pos] & 0x7F); pos += 1
                if iid in assoc:
                    assoc[iid] = idxs
        def apply(iid, is_alpha):
            idxs = assoc.get(iid) or []
            cand = [self.props[i - 1] for i in idxs
                    if 1 <= i <= len(self.props)]
            if not idxs and not is_alpha:
                cand = self.props
            for typ, off, ln in cand:
                if typ == b'ispe':
                    if ln < 12:
                        raise AvifError(8)
                    w, h = u32(d, off + 4), u32(d, off + 8)
                    if is_alpha:
                        if not r['alpha_ispe_w']:
                            r['alpha_ispe_w'], r['alpha_ispe_h'] = w, h
                    elif not r['has_ispe']:
                        r['ispe_w'], r['ispe_h'] = w, h
                        r['has_ispe'] = 1
                elif typ == b'av1C' and not is_alpha and not r['has_av1c']:
                    self.parse_av1c(off, ln)
                elif typ == b'colr' and not is_alpha and not r['colr_type']:
                    if ln >= 4:
                        r['colr_type'] = u32(d, off)
                elif typ == b'pixi' and not is_alpha and not r['pixi_depth']:
                    if ln >= 5:
                        r['pixi_depth'] = d[off + 5] if ln > 5 else 0
                elif typ == b'auxC' and is_alpha:
                    self.alpha_type_ok = 1
        apply(r['primary_item_id'], False)
        if r['alpha_item_id']:
            apply(r['alpha_item_id'], True)

    def parse_av1c(self, off, ln):
        d, r = self.d, self.r
        if ln < 4:
            raise AvifError(8)
        b0, b1, b2 = d[off], d[off + 1], d[off + 2]
        if (b0 & 0x80) == 0 or (b0 & 0x7F) != 1:
            raise AvifError(8)
        r['has_av1c'] = 1
        r['seq_profile'] = b1 >> 5
        r['seq_level'] = b1 & 0x1F
        r['seq_tier'] = b2 >> 7
        high = (b2 >> 6) & 1
        twelve = (b2 >> 5) & 1
        mono = (b2 >> 4) & 1
        subsx, subsy = (b2 >> 3) & 1, (b2 >> 2) & 1
        r['csp'] = b2 & 3
        if r['seq_profile'] == 2 and high:
            r['av1c_depth'] = 12 if twelve else 10
        else:
            r['av1c_depth'] = 10 if high else 8
        r['av1c_chroma'] = chroma_code(mono, subsx, subsy)
        self.av1c_config_obus = (off + 4, ln - 4)

    # ---------- OBU ----------
    def parse_obus(self, item):
        r = self.r
        # sequence header de av1C d'abord (si l'item n'en contient pas,
        # ou si la frame precede) ; celle de l'item ecrase ensuite.
        self._try_av1c_seq()
        pos = 0
        seen_frame_header = 0
        item_seq_seen = 0
        while pos < len(item):
            if r['obu_count'] >= 1024:
                raise AvifError(9)
            hdr = item[pos]
            if hdr & 0x80 or hdr & 1:
                raise AvifError(9)
            typ = (hdr >> 3) & 0xF
            ext = (hdr >> 2) & 1
            has_size = (hdr >> 1) & 1
            p = pos + 1
            if ext:
                if p >= len(item):
                    raise AvifError(9)
                p += 1
            if has_size:
                br = BR(item, p, len(item))
                size = br.leb128()
                if br.err:
                    raise AvifError(9)
                p = br.pos // 8
            else:
                size = len(item) - p
            if p + size > len(item):
                raise AvifError(9)
            payload = item[p:p + size]
            r['obu_count'] += 1
            r['obu_mask'] |= 1 << typ
            if typ == 1:
                if not item_seq_seen:
                    item_seq_seen = 1
                    self.parse_seq(payload)
                    r['seq_seen'] = 1
            elif typ == 3 or typ == 7:
                if typ == 3 and not seen_frame_header:
                    seen_frame_header = 1
                    self.parse_frame_header(payload, is_frame_obu=False, item_rel=p)
                    r['frame_seen'] = 1
            elif typ == 6:
                if not seen_frame_header:
                    seen_frame_header = 1
                    r['_frame_obu_rel'] = pos
                    r['_frame_obu_hdr_len'] = p - pos
                    r['_frame_obu_size'] = size
                    self.parse_frame_header(payload, is_frame_obu=True,
                                            item_rel=p)
                    r['frame_seen'] = 1
            elif typ == 4:
                self.parse_tile_group(payload, item_rel=p)
            # 2 TD, 5 metadata, 8 tile list, 15 padding, reserves : ignores
            pos = p + size
        if not r['seq_seen']:
            raise AvifError(10)
        r['tiles_total'] = r['tile_cols'] * r['tile_rows']


    def _try_av1c_seq(self):
        r = self.r
        if not getattr(self, 'av1c_config_obus', None):
            return
        off, ln = self.av1c_config_obus
        sub = self.d[off:off + ln]
        if not sub:
            return
        hdr = sub[0]
        if (hdr >> 3) & 0xF != 1 or (hdr & 0x81):
            return
        p = 1 + ((hdr >> 2) & 1)
        try:
            if (hdr >> 1) & 1:
                br = BR(sub, p, len(sub))
                size = br.leb128()
                if br.err:
                    return
                p = br.pos // 8
            else:
                size = len(sub) - p
            if p + size > len(sub):
                return
            self.parse_seq(sub[p:p + size])
            r['seq_seen'] = 1
        except AvifError:
            r['seq_seen'] = 0

    def parse_seq(self, payload):
        r = self.r
        br = BR(payload)
        s = {}
        s['profile'] = br.f(3)
        s['still'] = br.f(1)
        s['reduced'] = br.f(1)
        s['decoder_model_present'] = 0
        s['equal_picture_interval'] = 0
        s['buffer_removal_len_m1'] = 0
        s['frame_pres_len_m1'] = 0
        s['op_cnt_m1'] = 0
        s['op_idc'] = [0] * 32
        s['op_dmp'] = [0] * 32
        if s['reduced']:
            s['level'] = br.f(5)
            s['tier'] = 0
        else:
            timing = br.f(1)
            if timing:
                br.f(32); br.f(32)
                s['equal_picture_interval'] = br.f(1)
                if s['equal_picture_interval']:
                    br.uvlc()
                s['decoder_model_present'] = br.f(1)
                if s['decoder_model_present']:
                    s['buffer_delay_len_m1'] = br.f(5)
                    br.f(32)
                    s['buffer_removal_len_m1'] = br.f(5)
                    s['frame_pres_len_m1'] = br.f(5)
            idd_present = br.f(1)
            s['op_cnt_m1'] = br.f(5)
            for i in range(s['op_cnt_m1'] + 1):
                s['op_idc'][i] = br.f(12)
                lvl = br.f(5)
                tier = br.f(1) if lvl > 7 else 0
                if i == 0:
                    s['level'], s['tier'] = lvl, tier
                if s['decoder_model_present']:
                    s['op_dmp'][i] = br.f(1)
                    if s['op_dmp'][i]:
                        n = s['buffer_delay_len_m1'] + 1
                        br.f(n); br.f(n); br.f(1)
                if idd_present:
                    if br.f(1):
                        br.f(4)
        s['frame_w_bits'] = br.f(4) + 1
        s['frame_h_bits'] = br.f(4) + 1
        s['max_frame_w'] = br.f(s['frame_w_bits']) + 1
        s['max_frame_h'] = br.f(s['frame_h_bits']) + 1
        if s['reduced']:
            s['frame_id_present'] = 0
        else:
            s['frame_id_present'] = br.f(1)
        s['delta_frame_id_len_m2'] = 0
        s['add_frame_id_len_m1'] = 0
        if s['frame_id_present']:
            s['delta_frame_id_len_m2'] = br.f(4)
            s['add_frame_id_len_m1'] = br.f(3)
        s['use128'] = br.f(1)
        s['enable_filter_intra'] = br.f(1)
        s['enable_intra_edge_filter'] = br.f(1)
        if s['reduced']:
            s['enable_warped'] = 0
            s['enable_order_hint'] = 0
            s['enable_ref_frame_mvs'] = 0
            s['seq_force_sct'] = 2
            s['seq_force_imv'] = 2
            s['order_hint_bits'] = 0
        else:
            br.f(1); br.f(1)  # interintra, masked compound
            s['enable_warped'] = br.f(1)
            br.f(1)  # dual filter
            s['enable_order_hint'] = br.f(1)
            if s['enable_order_hint']:
                br.f(1)  # jnt comp
                s['enable_ref_frame_mvs'] = br.f(1)
            else:
                s['enable_ref_frame_mvs'] = 0
            if br.f(1):
                s['seq_force_sct'] = 2
            else:
                s['seq_force_sct'] = br.f(1)
            if s['seq_force_sct'] > 0:
                if br.f(1):
                    s['seq_force_imv'] = 2
                else:
                    s['seq_force_imv'] = br.f(1)
            else:
                s['seq_force_imv'] = 2
            s['order_hint_bits'] = br.f(3) + 1 if s['enable_order_hint'] else 0
        s['enable_superres'] = br.f(1)
        s['enable_cdef'] = br.f(1)
        s['enable_restoration'] = br.f(1)
        # color_config
        high = br.f(1)
        if s['profile'] == 2 and high:
            s['depth'] = 12 if br.f(1) else 10
        elif s['profile'] <= 2:
            s['depth'] = 10 if high else 8
        else:
            raise AvifError(10)
        if s['profile'] == 1:
            s['mono'] = 0
        else:
            s['mono'] = br.f(1)
        s['num_planes'] = 1 if s['mono'] else 3
        if br.f(1):
            s['cp'], s['tc'], s['mc'] = br.f(8), br.f(8), br.f(8)
        else:
            s['cp'] = s['tc'] = s['mc'] = 2
        s['csp'] = 0
        s['separate_uv'] = 0
        if s['mono']:
            s['full_range'] = br.f(1)
            s['subsx'] = s['subsy'] = 1
        elif s['cp'] == 1 and s['tc'] == 13 and s['mc'] == 0:
            s['full_range'] = 1
            s['subsx'] = s['subsy'] = 0
            s['separate_uv'] = br.f(1)
        else:
            s['full_range'] = br.f(1)
            if s['profile'] == 0:
                s['subsx'] = s['subsy'] = 1
            elif s['profile'] == 1:
                s['subsx'] = s['subsy'] = 0
            elif s['depth'] == 12:
                s['subsx'] = br.f(1)
                s['subsy'] = br.f(1) if s['subsx'] else 0
            else:
                s['subsx'], s['subsy'] = 1, 0
            if s['subsx'] and s['subsy']:
                s['csp'] = br.f(2)
            s['separate_uv'] = br.f(1)
        s['film_grain_present'] = br.f(1)
        if br.err or not br.trailing():
            raise AvifError(10)
        self.seq = s
        r.update(
            seq_profile=s['profile'], still=s['still'], reduced=s['reduced'],
            frame_w_bits=s['frame_w_bits'], frame_h_bits=s['frame_h_bits'],
            max_frame_w=s['max_frame_w'], max_frame_h=s['max_frame_h'],
            frame_id_present=s['frame_id_present'],
            use128=s['use128'], enable_cdef=s['enable_cdef'],
            enable_filter_intra=s.get('enable_filter_intra',0),
            enable_intra_edge_filter=s.get('enable_intra_edge_filter',0),
            enable_restoration=s['enable_restoration'],
            enable_superres=s['enable_superres'],
            film_grain_present=s['film_grain_present'],
            depth=s['depth'], mono=s['mono'], num_planes=s['num_planes'],
            cp=s['cp'], tc=s['tc'], mc=s['mc'], full_range=s['full_range'],
            subsx=s['subsx'], subsy=s['subsy'], csp=s['csp'],
            separate_uv=s['separate_uv'],
            chroma=chroma_code(s['mono'], s['subsx'], s['subsy']),
            order_hint_bits=s['order_hint_bits'],
            enable_order_hint=s['enable_order_hint'],
            enable_warped_seq=s['enable_warped'],
            seq_force_sct=s['seq_force_sct'], seq_force_imv=s['seq_force_imv'],
        )
        if not r['has_av1c']:
            r['seq_level'], r['seq_tier'] = s['level'], s['tier']

    def parse_frame_header(self, payload, is_frame_obu, item_rel=0):
        r, s = self.r, self.seq
        if s is None:
            raise AvifError(11)
        br = BR(payload)
        r['_frame_item_rel'] = item_rel
        id_len = s['add_frame_id_len_m1'] + s['delta_frame_id_len_m2'] + 3
        if s['reduced']:
            r['show_existing'] = 0
            r['frame_type'] = 0
            r['show_frame'] = 1
            showable = 0
            frame_intra = 1
            r['error_resilient'] = 1
        else:
            r['show_existing'] = br.f(1)
            if r['show_existing']:
                br.f(3)
                if s['decoder_model_present'] and not s['equal_picture_interval']:
                    br.f(s['frame_pres_len_m1'] + 1)
                if s['frame_id_present']:
                    br.f(id_len)
                if br.err:
                    raise AvifError(11)
                return
            r['frame_type'] = br.f(2)
            frame_intra = r['frame_type'] in (0, 2)
            r['show_frame'] = br.f(1)
            if r['show_frame'] and s['decoder_model_present'] \
                    and not s['equal_picture_interval']:
                br.f(s['frame_pres_len_m1'] + 1)
            showable = (r['frame_type'] != 0) if r['show_frame'] else br.f(1)
            if r['frame_type'] == 3 or (r['frame_type'] == 0 and r['show_frame']):
                r['error_resilient'] = 1
            else:
                r['error_resilient'] = br.f(1)
        r['disable_cdf'] = br.f(1)
        if s['seq_force_sct'] == 2:
            r['allow_sct'] = br.f(1)
        else:
            r['allow_sct'] = s['seq_force_sct']
        if r['allow_sct']:
            r['force_int_mv'] = br.f(1) if s['seq_force_imv'] == 2 \
                else s['seq_force_imv']
        else:
            r['force_int_mv'] = 0
        if frame_intra:
            r['force_int_mv'] = 1
        if s['frame_id_present']:
            br.f(id_len)
        if r['frame_type'] == 3:
            r['frame_size_override'] = 1
        elif s['reduced']:
            r['frame_size_override'] = 0
        else:
            r['frame_size_override'] = br.f(1)
        r['order_hint'] = br.f(s['order_hint_bits'])
        if frame_intra or r['error_resilient']:
            r['primary_ref'] = 7
        else:
            r['primary_ref'] = br.f(3)
        if s['decoder_model_present']:
            if br.f(1):
                for i in range(s['op_cnt_m1'] + 1):
                    if s['op_dmp'][i]:
                        # temporal/spatial id = 0 (pas d'extension OBU geree)
                        idc = s['op_idc'][i]
                        if idc == 0 or ((idc & 1) and (idc & 0x100)):
                            br.f(s['buffer_removal_len_m1'] + 1)
        if r['frame_type'] == 3 or (r['frame_type'] == 0 and r['show_frame']):
            r['refresh_flags'] = 0xFF
        else:
            r['refresh_flags'] = br.f(8)
        if (not frame_intra) or r['refresh_flags'] != 0xFF:
            if r['error_resilient'] and s['enable_order_hint']:
                for _ in range(8):
                    br.f(s['order_hint_bits'])
        if not frame_intra:
            # phase 1 : parametres intra seulement, refus documente propre
            r['frame_non_intra'] = 1
            if br.err:
                raise AvifError(11)
            return
        self.frame_size(br)
        self.render_size(br)
        if r['allow_sct'] and r['upscaled_w'] == r['frame_w']:
            r['allow_intrabc'] = br.f(1)
        if not (s['reduced'] or r['disable_cdf']):
            br.f(1)  # disable_frame_end_update_cdf
        self.tile_info(br)
        self.quantization(br)
        self.segmentation(br)
        # delta_q / delta_lf
        r['delta_q_present'] = 0
        r['delta_q_res'] = 0
        r['delta_lf_present'] = 0
        r['delta_lf_res'] = 0
        r['delta_lf_multi'] = 0
        if r['base_q'] > 0:
            r['delta_q_bitpos'] = (r['item_off'] + r.get('_frame_item_rel', 0)) * 8 + br.pos
            r['delta_q_present'] = br.f(1)
            if r['delta_q_present']:
                r['delta_q_res'] = br.f(2)
        if r['delta_q_present']:
            if not r['allow_intrabc']:
                r['delta_lf_bitpos'] = (r['item_off'] + r.get('_frame_item_rel', 0)) * 8 + br.pos
                r['delta_lf_present'] = br.f(1)
                if r['delta_lf_present']:
                    r['delta_lf_res'] = br.f(2)
                    r['delta_lf_multi'] = br.f(1)
        # coded / all lossless
        seg_q = getattr(self, 'seg_feature_q', [0] * 8)
        coded = 1
        for i in range(8):
            qindex = max(0, min(255, r['base_q'] + seg_q[i])) \
                if r['seg_enabled'] else r['base_q']
            dq = self.quant_deltas
            if not (qindex == 0 and dq[0] == 0 and dq[1] == 0 and dq[2] == 0
                    and dq[3] == 0 and dq[4] == 0):
                coded = 0
        r['coded_lossless'] = coded
        r['all_lossless'] = 1 if coded and r['frame_w'] == r['upscaled_w'] else 0
        self.loop_filter(br)
        self.cdef(br)
        self.lr(br)
        # tx mode
        r['tx_mode'] = 0 if coded else (2 if br.f(1) else 1)
        r['reference_select'] = 0
        r['skip_mode_present'] = 0
        r['allow_warped'] = 0  # intra
        r['reduced_tx_set'] = br.f(1)
        # global motion : intra -> rien
        self.film_grain(br, showable)
        if br.err:
            raise AvifError(11)
        if is_frame_obu:
            r['_frame_header_bits'] = br.pos
            if not br.byte_align():
                raise AvifError(13)
            hdr_bytes = br.pos // 8
            r['header_bytes_frame'] = hdr_bytes
            tg = payload[hdr_bytes:]
            r['tg_off'] = item_rel + hdr_bytes
            r['tg_len'] = len(tg)
            self.parse_tile_group(tg, item_rel=item_rel + hdr_bytes)
        else:
            if not br.trailing():
                raise AvifError(13)

    def frame_size(self, br):
        r, s = self.r, self.seq
        if r['frame_size_override']:
            r['frame_w'] = br.f(s['frame_w_bits']) + 1
            r['frame_h'] = br.f(s['frame_h_bits']) + 1
        else:
            r['frame_w'] = s['max_frame_w']
            r['frame_h'] = s['max_frame_h']
        # superres
        use_superres = br.f(1) if s['enable_superres'] else 0
        if use_superres:
            r['superres_denom'] = br.f(3) + 9
        else:
            r['superres_denom'] = 8
        r['upscaled_w'] = r['frame_w']
        r['frame_w'] = (r['upscaled_w'] * 8 + r['superres_denom'] // 2) \
            // r['superres_denom']
        if r['frame_w'] == 0 or r['frame_h'] == 0:
            raise AvifError(11)

    def render_size(self, br):
        r = self.r
        if br.f(1):
            r['render_w'] = br.f(16) + 1
            r['render_h'] = br.f(16) + 1
        else:
            r['render_w'] = r['upscaled_w']
            r['render_h'] = r['frame_h']

    def tile_info(self, br):
        r, s = self.r, self.seq
        mi_cols = 2 * ((r['frame_w'] + 7) >> 3)
        mi_rows = 2 * ((r['frame_h'] + 7) >> 3)
        if s['use128']:
            sb_cols, sb_rows, sb_shift = (mi_cols + 31) >> 5, (mi_rows + 31) >> 5, 5
        else:
            sb_cols, sb_rows, sb_shift = (mi_cols + 15) >> 4, (mi_rows + 15) >> 4, 4
        sb_size = sb_shift + 2
        max_tile_width_sb = 4096 >> sb_size
        max_tile_area_sb = (4096 * 2304) >> (2 * sb_size)
        min_log2_cols = tile_log2(max_tile_width_sb, sb_cols)
        max_log2_cols = tile_log2(1, min(sb_cols, 64))
        max_log2_rows = tile_log2(1, min(sb_rows, 64))
        min_log2_tiles = max(min_log2_cols,
                             tile_log2(max_tile_area_sb, sb_rows * sb_cols))
        r['uniform_tiles'] = br.f(1)
        if r['uniform_tiles']:
            cols_log2 = min_log2_cols
            while cols_log2 < max_log2_cols:
                if br.f(1):
                    cols_log2 += 1
                else:
                    break
            tile_w_sb = (sb_cols + (1 << cols_log2) - 1) >> cols_log2
            starts = list(range(0, sb_cols, tile_w_sb))
            self.mi_col_starts = [x << sb_shift for x in starts] + [mi_cols]
            r['tile_cols'] = len(starts)
            r['tile_cols_log2'] = cols_log2
            min_log2_rows = max(min_log2_tiles - cols_log2, 0)
            rows_log2 = min_log2_rows
            while rows_log2 < max_log2_rows:
                if br.f(1):
                    rows_log2 += 1
                else:
                    break
            tile_h_sb = (sb_rows + (1 << rows_log2) - 1) >> rows_log2
            starts = list(range(0, sb_rows, tile_h_sb))
            self.mi_row_starts = [x << sb_shift for x in starts] + [mi_rows]
            r['tile_rows'] = len(starts)
            r['tile_rows_log2'] = rows_log2
        else:
            widest = 0
            start = 0
            starts = []
            while start < sb_cols:
                if len(starts) >= 64:
                    raise AvifError(11)
                starts.append(start << sb_shift)
                max_w = min(sb_cols - start, max_tile_width_sb)
                size_sb = br.ns(max_w) + 1
                widest = max(widest, size_sb)
                start += size_sb
                if br.err:
                    raise AvifError(11)
            self.mi_col_starts = starts + [mi_cols]
            r['tile_cols'] = len(starts)
            r['tile_cols_log2'] = tile_log2(1, r['tile_cols'])
            if min_log2_tiles > 0:
                area = (sb_rows * sb_cols) >> (min_log2_tiles + 1)
            else:
                area = sb_rows * sb_cols
            max_h_sb = max(area // widest, 1)
            start = 0
            starts = []
            while start < sb_rows:
                if len(starts) >= 64:
                    raise AvifError(11)
                starts.append(start << sb_shift)
                max_h = min(sb_rows - start, max_h_sb)
                size_sb = br.ns(max_h) + 1
                start += size_sb
                if br.err:
                    raise AvifError(11)
            self.mi_row_starts = starts + [mi_rows]
            r['tile_rows'] = len(starts)
            r['tile_rows_log2'] = tile_log2(1, r['tile_rows'])
        if r['tile_cols'] > 64 or r['tile_rows'] > 64 or \
                r['tile_cols'] * r['tile_rows'] > 4096:
            raise AvifError(11)
        if r['tile_cols_log2'] > 0 or r['tile_rows_log2'] > 0:
            r['ctx_update_tile_id'] = br.f(r['tile_rows_log2'] +
                                           r['tile_cols_log2'])
            r['tile_size_bytes'] = br.f(2) + 1
        else:
            r['ctx_update_tile_id'] = 0
            r['tile_size_bytes'] = 1
        if r['ctx_update_tile_id'] >= r['tile_cols'] * r['tile_rows']:
            raise AvifError(11)

    def read_delta_q(self, br):
        return br.su(7) if br.f(1) else 0

    def quantization(self, br):
        r, s = self.r, self.seq
        r['base_q'] = br.f(8)
        dq_y = self.read_delta_q(br)
        if s['num_planes'] > 1:
            r['diff_uv_bitpos'] = (r['item_off'] + r.get('_frame_item_rel', 0)) * 8 + br.pos
            diff_uv = br.f(1) if s['separate_uv'] else 0
            dq_u_dc = self.read_delta_q(br)
            dq_u_ac = self.read_delta_q(br)
            if diff_uv:
                dq_v_dc = self.read_delta_q(br)
                dq_v_ac = self.read_delta_q(br)
            else:
                dq_v_dc, dq_v_ac = dq_u_dc, dq_u_ac
        else:
            dq_u_dc = dq_u_ac = dq_v_dc = dq_v_ac = 0
        self.quant_deltas = [dq_y, dq_u_dc, dq_u_ac, dq_v_dc, dq_v_ac]
        r['using_qmatrix'] = br.f(1)
        if r['using_qmatrix']:
            r['qm_y_bitpos'] = (r['item_off'] + r.get('_frame_item_rel', 0)) * 8 + br.pos
            r['qm_y'], r['qm_u'] = br.f(4), br.f(4)
            r['qm_v_separate'] = s['separate_uv']
            r['qm_v'] = br.f(4) if s['separate_uv'] else r['qm_u']

    def segmentation(self, br):
        r = self.r
        r['seg_enabled'] = br.f(1)
        self.seg_feature_q = [0] * 8
        if not r['seg_enabled']:
            return
        if r['primary_ref'] == 7:
            update_data = 1
        else:
            if br.f(1):
                br.f(1)
            update_data = br.f(1)
        if not update_data:
            return
        bits = [8, 6, 6, 6, 6, 3, 0, 0]
        signed = [1, 1, 1, 1, 1, 0, 0, 0]
        maxv = [255, 63, 63, 63, 63, 7, 0, 0]
        for i in range(8):
            for j in range(8):
                if br.f(1):
                    if signed[j]:
                        v = br.su(1 + bits[j])
                        v = max(-maxv[j], min(maxv[j], v))
                    else:
                        v = min(br.f(bits[j]), maxv[j])
                    if j == 0:
                        self.seg_feature_q[i] = v

    def loop_filter(self, br):
        r, s = self.r, self.seq
        # defauts setup_past_independence (primary_ref=7 / lossless)
        r['lf_ref_deltas'] = [1, 0, 0, 0, -1, 0, -1, -1]
        r['lf_mode_deltas'] = [0, 0]
        r['lf_delta_update'] = 0
        if r['coded_lossless'] or r['allow_intrabc']:
            r['lf_levels'] = [0, 0, 0, 0]
            r['lf_sharpness'] = 0
            r['lf_delta_enabled'] = 0
            return
        # position bit des niveaux (pour chirurgie de corpus v50)
        r['lf_bitpos'] = (r['item_off'] + r.get('_frame_item_rel', 0)) * 8 + br.pos
        lv0, lv1 = br.f(6), br.f(6)
        r['lf_levels'] = [lv0, lv1, 0, 0]
        if s['num_planes'] > 1 and (lv0 or lv1):
            r['lf_levels'][2] = br.f(6); r['lf_levels'][3] = br.f(6)
        r['lf_sharpness'] = br.f(3)
        r['lf_delta_enabled'] = br.f(1)
        if r['lf_delta_enabled']:
            r['lf_delta_update'] = br.f(1)
            if r['lf_delta_update']:
                for i in range(8):
                    if br.f(1):
                        r['lf_ref_deltas'][i] = br.su(7)
                for i in range(2):
                    if br.f(1):
                        r['lf_mode_deltas'][i] = br.su(7)

    def cdef(self, br):
        r, s = self.r, self.seq
        if r['coded_lossless'] or r['allow_intrabc'] or not s['enable_cdef']:
            return
        r['cdef_damping'] = br.f(2) + 3
        cdef_bits = br.f(2)
        r['cdef_bits'] = cdef_bits
        # paires (pri, sec) par jeu : Y puis UV si >1 plan ; sec brut
        # 3 remappe en 4 (spec cdef_params), comme avif.inc
        r['cdef_strengths'] = []
        for _ in range(1 << cdef_bits):
            pri, sec = br.f(4), br.f(2)
            r['cdef_strengths'].append((pri, 4 if sec == 3 else sec))
            if s['num_planes'] > 1:
                pri, sec = br.f(4), br.f(2)
                r['cdef_strengths'].append((pri, 4 if sec == 3 else sec))

    def lr(self, br):
        # lr_params spec 5.9.20 : FrameRestorationType remappe
        # {0:NONE, 1:SWITCHABLE(3), 2:WIENER(1), 3:SGRPROJ(2)},
        # LoopRestorationSize[0] = 256 >> (2 - lr_unit_shift),
        # chroma >> lr_uv_shift. Valeurs exposees pour les tests v51.
        r, s = self.r, self.seq
        r['lr_type'] = [0, 0, 0]
        r['uses_lr'] = 0
        r['lr_unit_shift'] = 0
        r['lr_uv_shift'] = 0
        r['lr_unit_size'] = [64, 64, 64]
        if r['all_lossless'] or r['allow_intrabc'] or not s['enable_restoration']:
            return
        r['lr_bitpos'] = (r['item_off'] + r.get('_frame_item_rel', 0)) * 8 + br.pos
        remap = [0, 3, 1, 2]
        uses_lr = uses_chroma = 0
        for i in range(s['num_planes']):
            lr_type = remap[br.f(2)]
            r['lr_type'][i] = lr_type
            if lr_type != 0:
                uses_lr = 1
                if i > 0:
                    uses_chroma = 1
        r['uses_lr'] = uses_lr
        if uses_lr:
            if s['use128']:
                shift = br.f(1) + 1
            else:
                shift = br.f(1)
                if shift:
                    shift += br.f(1)
            r['lr_unit_shift'] = shift
            uv_shift = 0
            if s['subsx'] and s['subsy'] and uses_chroma:
                uv_shift = br.f(1)
            r['lr_uv_shift'] = uv_shift
            size0 = 256 >> (2 - shift)
            r['lr_unit_size'] = [size0, size0 >> uv_shift,
                                 size0 >> uv_shift]

    def film_grain(self, br, showable):
        # v55 grain : parametres complets stockes (r['grain']) +
        # positions de bits relatives au payload frame pour la
        # chirurgie d'en-tete des tests (header_surgery).
        r, s = self.r, self.seq
        if not s['film_grain_present'] or (not r['show_frame'] and not showable):
            return
        r['_grain_bit_start'] = br.pos
        r['apply_grain'] = br.f(1)
        if not r['apply_grain']:
            r['_grain_bit_end'] = br.pos
            return
        g = dict(seed=br.f(16), update=1, y_points=[], cb_points=[],
                 cr_points=[], chroma_from_luma=0, ar_y=[], ar_cb=[],
                 ar_cr=[])
        if r['frame_type'] == 1:
            g['update'] = br.f(1)
        if not g['update']:
            g['ref_idx'] = br.f(3)
            r['grain'] = g
            r['_grain_bit_end'] = br.pos
            return
        num_y = br.f(4)
        for _ in range(num_y):
            g['y_points'].append((br.f(8), br.f(8)))
        chroma_from_luma = 0 if s['mono'] else br.f(1)
        g['chroma_from_luma'] = chroma_from_luma
        if s['mono'] or chroma_from_luma or \
                (s['subsx'] and s['subsy'] and num_y == 0):
            num_cb = num_cr = 0
        else:
            num_cb = br.f(4)
            for _ in range(num_cb):
                g['cb_points'].append((br.f(8), br.f(8)))
            num_cr = br.f(4)
            for _ in range(num_cr):
                g['cr_points'].append((br.f(8), br.f(8)))
        g['grain_scaling_minus_8'] = br.f(2)
        lag = br.f(2)
        g['ar_coeff_lag'] = lag
        num_pos_luma = 2 * lag * (lag + 1)
        if num_y:
            num_pos_chroma = num_pos_luma + 1
            for _ in range(num_pos_luma):
                g['ar_y'].append(br.f(8))
        else:
            num_pos_chroma = num_pos_luma
        if chroma_from_luma or num_cb:
            for _ in range(num_pos_chroma):
                g['ar_cb'].append(br.f(8))
        if chroma_from_luma or num_cr:
            for _ in range(num_pos_chroma):
                g['ar_cr'].append(br.f(8))
        g['ar_coeff_shift_minus_6'] = br.f(2)
        g['grain_scale_shift'] = br.f(2)
        if num_cb:
            g['cb_mult'] = br.f(8); g['cb_luma_mult'] = br.f(8)
            g['cb_offset'] = br.f(9)
        if num_cr:
            g['cr_mult'] = br.f(8); g['cr_luma_mult'] = br.f(8)
            g['cr_offset'] = br.f(9)
        g['overlap'] = br.f(1); g['clip'] = br.f(1)
        r['grain'] = g
        r['_grain_bit_end'] = br.pos

    def parse_tile_group(self, payload, item_rel=0):
        r = self.r
        num_tiles = r['tile_cols'] * r['tile_rows']
        if num_tiles == 0:
            raise AvifError(12)
        br = BR(payload)
        present = br.f(1) if num_tiles > 1 else 0
        if num_tiles == 1 or not present:
            tg_start, tg_end = 0, num_tiles - 1
        else:
            bits = r['tile_cols_log2'] + r['tile_rows_log2']
            tg_start = br.f(bits)
            tg_end = br.f(bits)
        if br.err or tg_start > tg_end or tg_end >= num_tiles:
            raise AvifError(12)
        if not br.byte_align():
            raise AvifError(13)
        pos = br.pos // 8
        if r['tg_len'] == 0:
            r['tg_off'] = item_rel
            r['tg_len'] = len(payload)
        r['tile_start'] = tg_start
        r['tile_end'] = tg_end
        remaining = len(payload) - pos
        for t in range(tg_start, tg_end + 1):
            if t == tg_end:
                tile_size = remaining
                tile_off = pos
            else:
                tsb = r['tile_size_bytes']
                if remaining < tsb:
                    raise AvifError(12)
                tile_size = int.from_bytes(payload[pos:pos + tsb],
                                           'little') + 1
                tile_off = pos + tsb
                if tile_size > remaining - tsb:
                    raise AvifError(12)
                remaining -= tile_size + tsb
                pos = tile_off + tile_size
            if tile_size <= 0:
                raise AvifError(12)
            if len(self.tiles) < 32:
                self.tiles.append((item_rel + tile_off, tile_size))
            r['tiles_located'] += 1

def chroma_code(mono, subsx, subsy):
    if mono:
        return 0
    if subsx and subsy:
        return 1
    if subsx and not subsy:
        return 2
    if not subsx and not subsy:
        return 3
    return 4  # 4:4:0

def parse_avif(data):
    """Retourne (dict champs, item_bytes, tiles, mi_col, mi_row)."""
    p = Parser(data)
    r = p.parse()
    item = data[r['item_off']:r['item_off'] + r['item_len']]
    return r, item, p.tiles, p.mi_col_starts, p.mi_row_starts

if __name__ == '__main__':
    import sys, json
    for path in sys.argv[1:]:
        data = open(path, 'rb').read()
        try:
            r, item, tiles, mc, mr = parse_avif(data)
            print(path, json.dumps(r), 'tiles', tiles)
        except AvifError as e:
            print(path, 'ERREUR', e.code)
