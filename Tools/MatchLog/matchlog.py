"""Reads the logs of matches (*.zhmatch), see Core/GameEngine/Include/Common/MatchLog.h.

  matchlog.py show <file>...              who played, who won, and the values of every player over time
  matchlog.py builds <file>...            the order in which every player built, with the minute
  matchlog.py table <file or folder>...   one line per player of all matches, separated by tabs, to calculate with
  matchlog.py replay <file> [out.rep]     takes the recording out, the game can play it
  matchlog.py check <file> <game folder>  calculates the whole match again and compares it with the checksums of the recording
"""
import collections, glob, os, re, struct, subprocess, sys, tempfile, zlib

NAMES = 'cash earned spent army base gatherers builders depots factories defenses troops aircraft power used rank points'.split()
KINDS = dict(E='easy', M='medium', H='hard', X='Maverick Hard', F='Maverick', G='guest', human='human')
LIMIT = 200 << 20  # a file from somebody else must not fill the memory
# ... and must not say anything: every text that is shown has to look like one of the game
ALLOWED = dict(name=r'[A-Za-z0-9_\-]{1,64}', map=r"[A-Za-z0-9_'()\[\]. \-]{1,40}", game=r'[A-Za-z0-9.\- ]{1,40} [0-9a-zA-Z]{1,40} exe=[0-9A-F]{8}', date=r'\d{4}-\d\d-\d\d', mode=r'skirmish|lan|online', mark=r'\d{1,7} [a-z ]{1,30}')


def only(what, text):
    if not re.fullmatch(ALLOWED[what], text):
        raise ValueError(f'unexpected text for {what}')
    return text


def minute(frame):
    return '%d:%02d' % (frame // 1800, frame % 1800 // 30)


class Match:
    def __init__(self, path):
        self.path, self.info, self.kinds = path, {}, {}
        self.players, self.values, self.events, self.out, self.marks, self.end = {}, collections.defaultdict(list), [], {}, [], 0
        unpacker = zlib.decompressobj()
        with open(path, 'rb') as file:
            data = unpacker.decompress(file.read(), LIMIT)
        if unpacker.unconsumed_tail or not unpacker.eof or not data.startswith(b'ZHMATCH 1\n'):
            raise ValueError(f'{path} is not a complete log of a match')
        text, _, rest = data.partition(b'\nREPLAY ')
        size, _, rest = rest.partition(b'\n')
        self.replay = rest[:int(size)]
        for line in text.decode('latin1').split('\n')[1:]:
            what, _, more = line.partition(' ')
            if what == 'T':
                number, name = more.split(' ', 1)
                self.kinds[int(number)] = only('name', name)
            elif what == 'P':
                p = more.split(' ')
                self.players[int(p[0])] = dict(slot=int(p[1]), kind=KINDS[p[2]], army=only('name', p[3]), team=int(p[4]), start=int(p[5]), local=len(p) > 6)
            elif what == 'V':
                v = [int(x) for x in more.split(' ')]
                self.values[v[1]].append((v[0], dict(zip(NAMES, v[2:]))))
            elif what in ('+', '-', 'x', 'c'):
                v = [int(x) for x in more.split(' ')]
                self.events.append((v[0], what, v[1], self.kinds[v[2]], *v[3:]))
            elif what in ('science', 'upgrade'):
                frame, player, name = more.split(' ', 2)
                self.events.append((int(frame), what, int(player), only('name', name)))
            elif what == 'out':
                frame, player = more.split(' ')
                self.out[int(player)] = int(frame)
            elif what == 'mark':
                self.marks.append(only('mark', more))
            elif what == 'end':
                self.end = int(more)
            elif what in ('game', 'date', 'mode'):
                self.info[what] = only(what, more)
            elif what == 'options':
                self.info['map'] = only('map', re.search(r'M=..([^;]*)', more)[1].split('/')[-1])

    def map(self):
        return self.info['map']

    def result(self, player):
        if player in self.out:
            return 'lost'
        team = self.players[player]['team']
        others = [p for p, v in self.players.items() if p != player and (team < 0 or v['team'] != team)]
        return 'won' if others and all(p in self.out for p in others) else 'open'

    def title(self, player):
        v = self.players[player]
        return f"{player} {v['kind']} {v['army'].replace('Faction', '')}" + (f" team {v['team'] + 1}" if v['team'] >= 0 else '')


def show(m):
    print(f"{os.path.basename(m.path)}: {m.map()}, {m.info['mode']}, {m.info['date']}, {minute(m.end)} min, game {m.info['game']}, recording {len(m.replay)} bytes", *(f'| {x}' for x in m.marks))
    for p in m.players:
        print(f"\n{m.title(p)}: {m.result(p)}" + (f" at {minute(m.out[p])}" if p in m.out else ''))
        count = collections.Counter(e[1] for e in m.events if e[2] == p)
        print(f"  built {count['+']}, lost {count['-']}, destroyed {count['x']}, captured {count['c']}, sciences {count['science']}, upgrades {count['upgrade']}")
        print('  minute' + ''.join(f'{n:>10}' for n in NAMES))
        every = max(1, len(m.values[p]) // 12)
        for frame, v in m.values[p][every - 1::every]:
            print(f'  {minute(frame):>6}' + ''.join(f'{v[n]:>10}' for n in NAMES))


def builds(m):
    for p in m.players:
        print(f'\n{m.title(p)}: {m.result(p)}')
        line = [f"{minute(e[0])} {e[3]}" for e in m.events if e[2] == p and e[1] in ('+', 'science', 'upgrade')]
        for i in range(0, min(len(line), 120), 4):
            print('  ' + ' | '.join(line[i:i + 4]))


def table(paths):
    files = [f for p in paths for f in (sorted(glob.glob(os.path.join(glob.escape(p), '**', '*.zhmatch'), recursive=True)) if os.path.isdir(p) else [p])]
    print('\t'.join(['file', 'game', 'date', 'mode', 'map', 'minutes', 'player', 'kind', 'army', 'team', 'result', 'built', 'lost', 'destroyed'] + [f'{n}@{t}' for t in (2, 5, 10, 15) for n in ('earned', 'army', 'base')]))
    for f in files:
        try:
            m = Match(f)
        except (ValueError, KeyError, IndexError, TypeError, zlib.error) as error:
            print(f'{f}: {error if type(error) is ValueError else type(error).__name__}', file=sys.stderr)
            continue
        for p, v in m.players.items():
            count = collections.Counter(e[1] for e in m.events if e[2] == p)
            at = {frame: x for frame, x in m.values[p]}
            row = [os.path.basename(f), m.info['game'].split(' ')[-2], m.info['date'], m.info['mode'], m.map(), '%.1f' % (m.end / 1800), p, v['kind'], v['army'], v['team'], m.result(p), count['+'], count['-'], count['x']]
            print('\t'.join(map(str, row + [at[t * 1800][n] if t * 1800 in at else '' for t in (2, 5, 10, 15) for n in ('earned', 'army', 'base')])))


def replay(m, out):
    if not m.replay:
        sys.exit('this log has no recording')
    with open(out, 'wb') as file:
        file.write(m.replay)


def check(m, game):
    with tempfile.TemporaryDirectory() as folder:
        rep = os.path.join(folder, 'match.rep')
        os.makedirs(os.path.join(folder, 'Replays'))
        replay(m, rep)
        run = subprocess.run([os.path.join(game, 'ZHDefinitive.exe'), '-headless', '-noaudio', '-quickstart', '-replay', rep], cwd=game, capture_output=True, text=True, errors='replace',
                             env=dict(os.environ, DEFINITIVE_OFFSCREEN='1', DEFINITIVE_USER_DATA=folder))
        found = re.findall(r'REPLAY_CRC_(\w+)(.*)', run.stdout + run.stderr)
        print(*(' '.join(f) for f in found if f[0] != 'CHECKPOINT') if found else ('no result',))
        return bool(found) and found[-1][0] == 'VERIFIED'


if __name__ == '__main__':
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    command, files = sys.argv[1], sys.argv[2:]
    if command == 'show':
        for f in files: show(Match(f))
    elif command == 'builds':
        for f in files: builds(Match(f))
    elif command == 'table':
        table(files)
    elif command == 'replay':
        out = files[1] if len(files) > 1 else os.path.splitext(files[0])[0] + '.rep'
        replay(Match(files[0]), out)
        print(out)
    elif command == 'check':
        sys.exit(0 if check(Match(files[0]), files[1]) else 1)
    else:
        sys.exit(__doc__)
