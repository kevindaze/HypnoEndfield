#!/usr/bin/env python3
"""Extract HypnoWorker 1.4 hypnosis progression, heroine archetypes, unlocks,
voice lines, and Traditional Chinese (zh-Hant) UI terms into hypnoworker-git/data/.
"""
import csv
import io
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, r'G:\Project\HypnoEndfield\tools')
from unity6_anim_parser import SerializedAssetFile

RES_PATH = r'C:\Users\User\Downloads\HypnoWorker1.4\HypnoWorker_Data\resources.assets'
DATA_DIR = Path(r'G:\Project\HypnoEndfield\hypnoworker-git\data')
DATA_DIR.mkdir(parents=True, exist_ok=True)


def read_text_asset(res: SerializedAssetFile, pid: int) -> str:
    d = res.read_object(pid)
    nlen, = struct.unpack_from('<i', d, 0)
    off = (4 + nlen + 3) & ~3
    slen, = struct.unpack_from('<i', d, off); off += 4
    return d[off:off+slen].decode('utf-8', 'replace')


def main():
    res = SerializedAssetFile(RES_PATH)
    by_name = {}
    for pid, _, sz, _ in res.by_class.get(49, []):
        nm = res.read_name(pid)
        by_name.setdefault(nm, []).append((pid, sz))

    # 1. Heroines & personality archetypes
    heroines = []
    for pid, _ in by_name.get('heroines', []):
        txt = read_text_asset(res, pid)
        for row in csv.DictReader(io.StringIO(txt)):
            if row.get('ID'):
                heroines.append({
                    'name_jp': row.get('ヒロイン', ''),
                    'id': row.get('ID', ''),
                    'archetype': row.get('性格', ''),
                    'call_name': row.get('呼び方', ''),
                    'weak_point': row.get('弱点', ''),
                    'voice_type': row.get('ボイス', ''),
                })

    # 2. Position unlocks
    pos_unlocks = []
    for pid, _ in by_name.get('unlocks', []):
        txt = read_text_asset(res, pid)
        for row in csv.DictReader(io.StringIO(txt)):
            uid = row.get('id', '')
            if uid.startswith('pos.') or row.get('分類') == '体位':
                pos_unlocks.append({
                    'id': uid,
                    'label_jp': row.get('名前', ''),
                    'condition': row.get('条件', ''),
                    'target_heroine': row.get('回数', ''),
                    'category': row.get('分類', ''),
                })

    # 3. MassageVoices
    massage_voices = {}
    for pid, _ in by_name.get('MassageVoices', []):
        for line in read_text_asset(res, pid).splitlines():
            parts = line.strip().split()
            if len(parts) >= 3:
                massage_voices.setdefault(parts[0], {})[parts[1]] = parts[2:]

    # 4. VoiceLines (4 personalities)
    voice_lines = []
    for idx, (pid, _) in enumerate(by_name.get('VoiceLines', [])):
        entries = {}
        for line in read_text_asset(res, pid).splitlines():
            if '\t' in line:
                k, v = line.split('\t', 1)
                entries[k.strip()] = v.strip()
        voice_lines.append({'slot': idx, 'pid': pid, 'entries': entries})

    # 5. zh-Hant UI terms (pid=13432 verified as Traditional Chinese)
    zh_hant_terms = {}
    for pid, _ in by_name.get('ui', []):
        txt = read_text_asset(res, pid)
        if '胯寬' in txt or '腰圍' in txt:
            for row in csv.reader(io.StringIO(txt)):
                if len(row) >= 2 and row[0] and row[1]:
                    if any(k in row[0] for k in ('催眠', 'トランス', '開発', '深度', '絶頂', '体位', '解除', '服従', '痴女', '正常位', '騎乗位', 'バック', 'フェラ', 'パイズリ', '素股', 'イラマ', '松葉', '側位', '駅弁', '平衡')):
                        zh_hant_terms[row[0]] = row[1]

    # 6. Audio clip index grouped by hypnosis/H category
    audio_groups = {}
    for pid, _, sz, _ in res.by_class.get(83, []):
        nm = res.read_name(pid)
        prefix = nm.split('_')[0]
        if prefix in ('moan1','moan2','moan3','moan4','moan5','oral','kiss','gasp','climax','breath','lover','sleep','hush','re','resist','lick','stroke','insert','come','spank','cry'):
            audio_groups.setdefault(prefix, []).append(nm)
    for k in audio_groups:
        audio_groups[k].sort()

    res.close()

    # 7. Canonical HypnoEndfield Phase 1 Hypnosis Stage -> EAI Expression & Unlock Mapping
    hypnosis_stages = [
        {
            'id': 'awake',
            'name_zh': '清醒',
            'depth_min': 0.0,
            'depth_max': 19.99,
            'eai_expression': {'gazeMode': 0, 'pupilShrink': False, 'gazeHold': False, 'mouthMode': 0, 'blushMode': 0, 'blushIndex': 0, 'climaxPreset': 0},
            'unlocked_phases': ['Standby'],
            'unlocked_positions': [],
            'voice_keys': ['re_reply_01', 're_scoff_01', 're_refuse_01'],
            'visual_overlay': {'vignette': 0.0, 'spiral_alpha': 0.0, 'pulse_hz': 0.0},
        },
        {
            'id': 'wary',
            'name_zh': '警戒／動搖',
            'depth_min': 20.0,
            'depth_max': 39.99,
            'eai_expression': {'gazeMode': 0, 'pupilShrink': False, 'gazeHold': False, 'mouthMode': 0, 'blushMode': 1, 'blushIndex': 1, 'climaxPreset': 1, 'presetStage': 1},
            'unlocked_phases': ['Standby'],
            'unlocked_positions': [],
            'voice_keys': ['re_puzzled_01', 're_wary_01', 're_startle_01'],
            'visual_overlay': {'vignette': 0.15, 'spiral_alpha': 0.12, 'pulse_hz': 0.5},
        },
        {
            'id': 'induction',
            'name_zh': '導入／恍惚',
            'depth_min': 40.0,
            'depth_max': 59.99,
            'eai_expression': {'gazeMode': 4, 'pupilShrink': True, 'gazeHold': True, 'mouthMode': 1, 'blushMode': 1, 'blushIndex': 3, 'climaxPreset': 3, 'presetStage': 1},
            'unlocked_phases': ['Standby', 'Insert'],
            'unlocked_positions': ['fella', 'paizuri', 'sumata', 'maesumata', 'ushirosumata'],
            'voice_keys': ['re_trance_01', 're_trance_02', 'hush_under_01'],
            'visual_overlay': {'vignette': 0.30, 'spiral_alpha': 0.25, 'pulse_hz': 0.8},
        },
        {
            'id': 'shallow_trance',
            'name_zh': '淺催眠',
            'depth_min': 60.0,
            'depth_max': 79.99,
            'eai_expression': {'gazeMode': 4, 'pupilShrink': True, 'gazeHold': True, 'mouthMode': 1, 'blushMode': 2, 'blushIndex': 3, 'climaxPreset': 3, 'presetStage': 2},
            'unlocked_phases': ['Standby', 'Insert', 'Weak'],
            'unlocked_positions': ['seijoui', 'tukue_grip', 'kabe_grip', 'neback_grip'],
            'voice_keys': ['re_ok_01', 're_ok_02', 'hush_under_02'],
            'visual_overlay': {'vignette': 0.42, 'spiral_alpha': 0.35, 'pulse_hz': 1.0},
        },
        {
            'id': 'deep_trance',
            'name_zh': '深催眠',
            'depth_min': 80.0,
            'depth_max': 94.99,
            'eai_expression': {'gazeMode': 1, 'pupilShrink': True, 'gazeHold': True, 'mouthMode': 2, 'blushMode': 2, 'blushIndex': 3, 'climaxPreset': 3, 'presetStage': 2},
            'unlocked_phases': ['Standby', 'Insert', 'Weak', 'Strong'],
            'unlocked_positions': ['seijoui2', 'kijoui', 'taimen', 'neback2_grip', 'matsuba', 'haimensokui'],
            'voice_keys': ['re_lover_01', 're_lover_02'],
            'visual_overlay': {'vignette': 0.55, 'spiral_alpha': 0.48, 'pulse_hz': 1.25},
        },
        {
            'id': 'obedient',
            'name_zh': '順從／完全支配',
            'depth_min': 95.0,
            'depth_max': 100.0,
            'eai_expression': {'gazeMode': 3, 'pupilShrink': True, 'gazeHold': False, 'mouthMode': 2, 'blushMode': 2, 'blushIndex': 3, 'climaxPreset': 3, 'presetStage': 3},
            'unlocked_phases': ['Standby', 'Insert', 'Weak', 'Strong', 'Finish', 'After'],
            'unlocked_positions': ['guriguri', 'irruma', 'ekiben', 'tachimatsuba', 'tachikanae', 'ijibalance'],
            'voice_keys': ['re_chijo_01', 're_chijo_02', 'expo_breath_01'],
            'visual_overlay': {'vignette': 0.65, 'spiral_alpha': 0.60, 'pulse_hz': 1.6},
        },
    ]

    (DATA_DIR / 'heroines.json').write_text(json.dumps(heroines, indent=2, ensure_ascii=False), encoding='utf-8')
    (DATA_DIR / 'position_unlocks.json').write_text(json.dumps(pos_unlocks, indent=2, ensure_ascii=False), encoding='utf-8')
    (DATA_DIR / 'massage_voices.json').write_text(json.dumps(massage_voices, indent=2, ensure_ascii=False), encoding='utf-8')
    (DATA_DIR / 'voice_lines.json').write_text(json.dumps(voice_lines, indent=2, ensure_ascii=False), encoding='utf-8')
    (DATA_DIR / 'zh_hant_terms.json').write_text(json.dumps(zh_hant_terms, indent=2, ensure_ascii=False), encoding='utf-8')
    (DATA_DIR / 'audio_index.json').write_text(json.dumps(audio_groups, indent=2, ensure_ascii=False), encoding='utf-8')
    (DATA_DIR / 'hypnosis_stages.json').write_text(json.dumps(hypnosis_stages, indent=2, ensure_ascii=False), encoding='utf-8')

    print(f"Extracted: heroines={len(heroines)}, pos_unlocks={len(pos_unlocks)}, "
          f"massage_voice_sets={len(massage_voices)}, voice_line_sets={len(voice_lines)}, "
          f"zh_hant_terms={len(zh_hant_terms)}, audio_groups={len(audio_groups)} "
          f"({sum(len(v) for v in audio_groups.values())} clips), stages={len(hypnosis_stages)}")


if __name__ == '__main__':
    main()
