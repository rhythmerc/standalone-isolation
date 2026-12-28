#!/usr/bin/env python3
"""Teaches a small BERT to tell which of MU-TH-UR's cards answers a question:   python3 train_model.py <the model's folder, from Hugging Face> <out folder> [how many rounds: 12]

The folder is that of cross-encoder/ms-marco-TinyBERT-L2-v2 (Apache License 2.0). It is shown a question with one of the sentences of src/mother/cards.txt at a time, and up to four of the
questions that are known for that sentence, and learns to give more than 0 to the right one alone; and whether that is a yes, a no or neither. src/mother/mind.cpp asks it in the same way, and
finds the ten sentences that it is asked about as this does (Cards::near).

training.jsonl has the questions. Qwen2.5 7B wrote them, and those are left that led Qwen2.5 14B back to a sentence; under "card": null are those that no sentence answers. The cards' own
questions (`?`) come on top. training_test.tsv is never trained on: 122 questions written by hand, and 200 of the cards' own.

With 0 rounds it only measures the model as it comes. Needs torch, transformers and a graphics card; takes some three minutes. After it comes pack_model.py, which wants the two files that this
writes: model.safetensors and questions.txt."""
import json, math, os, random, re, sys, time
from collections import defaultdict
import torch
from safetensors.torch import load_file, save_file
from tokenizers import BertWordPieceTokenizer
from transformers import BertConfig, BertModel

HERE = os.path.dirname(os.path.abspath(__file__))
MOST, KNOWN, BATCH, RATE = 10, 4, 32, 2e-4
YES_OR_NO = re.compile(r"(is|isnt|isn't|are|was|were|do|does|did|can|could|has|have|had|will|would|should|am)\b")

# --- Words, as in mind.cpp: kSame and kAlike, kPlain, cut, bare, alike, slip.
SAME = dict(old='age', aged='age', born='birth', birthplace='birth', birthday='birth', job='role', occupation='role', find='found', discovered='found', discover='found', lost='missing',
    disappear='missing', vanish='missing', big='long', size='long', length='long', gun='weapon', buy='bought', dead='death', die='death', died='death', alive='death', arrive='estimated',
    arrival='estimated', eta='estimated', back='return', employer='employee', own='owner', owns='owner', owned='owner', smoke='smoking', fast='travel', speed='travel', paid='payment',
    pay='payment', vessel='ship', mom='mother', mum='mother', everybody='everyone', anybody='anyone', synthetics='synthetic', photo='picture', onboard='aboard', board='aboard')
PLAIN = set('a an the is are was were be been am do does did has have had of to in on at for with and or by from please there now me tell show give us it its this that these those would could will '
            'should can may about'.split())
def cut(w):
    for end in ('ing', 'ies', 'ed', 's'):
        if w.endswith(end) and len(w) - len(end) >= 4 and not w.endswith('ss'): return w[:-len(end)]
    return w
def bare(text):
    all_ = (w[:-2] if w.endswith("'s") else w.replace("'", '') for w in re.findall(r"[a-z0-9]+(?:['-][a-z0-9]+)*", text.lower()))
    return [w for w in dict.fromkeys(all_) if w not in PLAIN]
def alike(w): return cut(SAME.get(cut(w), cut(w)))
def alikes(text): return frozenset(map(alike, bare(text)))
def slip(a, b): # one letter too many, too few, wrong, or two in the wrong order
    if abs(len(a) - len(b)) > 1: return False
    i = 0
    while i < min(len(a), len(b)) and a[i] == b[i]: i += 1
    return a[i:] == b[i + 1:] or a[i + 1:] == b[i:] or a[i + 1:] == b[i + 1:] or (a[i:i + 2] == b[i:i + 2][::-1] and a[i + 2:] == b[i + 2:])


def read_cards(folder):
    """The sentences, each with the words of its topic and its questions: those that lead to it (`?`), and those that only help to find it (`~`, and questions.txt)."""
    cards, keys, asked, more = [], [], [], []
    for line in open(os.path.join(folder, 'cards.txt'), encoding='utf8'):
        line = line.strip()
        if line.startswith('=='): keys = line.partition('|')[2].split(',')
        elif line.startswith('? '): asked += [q.strip().lower() for q in line[2:].split('/')]
        elif line.startswith('~ '): more += [q.strip().lower() for q in line[2:].split('/')]
        elif keys and (m := re.match(r'[SFHEW=]!? (.+)', line)):
            cards.append(dict(text=m[1], keys=frozenset().union(*map(alikes, keys)), asked=[q for q in asked if '*' not in q], more=more))
            asked, more = [], []
    at, card = {c['text']: c for c in cards}, None
    for line in open(os.path.join(folder, 'questions.txt'), encoding='utf8'):
        if line.startswith('~ '): card and card['more'].extend(q.strip().lower() for q in line[2:].split('/'))
        else: card = at.get(line.strip())
    return cards


class Near:
    """Cards::near: how much of a question is in a sentence, in a question that is known for it and in its topic, rare words counting more; and how near the meanings of the words are."""
    def __init__(self, cards, embed, numbers, without):
        self.embed, self.numbers, self.known, self.count = embed - embed.mean(0), numbers, {}, len(cards)
        self.lines = [(n, t, i > 0) for n, c in enumerate(cards) for i, t in enumerate([c['text']] + [q for q in c['asked'] + c['more'] if q not in without]) if bare(t)]
        sets, counts, words = [alikes(t) for _, t, _ in self.lines], defaultdict(set), sorted({w for _, t, _ in self.lines for w in bare(t)})
        for (n, _, _), s in zip(self.lines, sets):
            for w in s: counts[w].add(n)
        self.rare = {w: math.log(1 + len(cards) / len(n)) for w, n in counts.items()}
        for c in cards:
            for w in c['keys']: self.rare.setdefault(w, math.log(1 + len(cards) / 8))
        self.at, at = {w: i for i, w in enumerate(self.rare)}, {w: i for i, w in enumerate(words)}
        self.weights = torch.tensor(list(self.rare.values())).cuda()
        def holds(sets):
            x = torch.zeros(len(sets), len(self.at))
            for i, s in enumerate(sets): x[i, [self.at[w] for w in s]] = 1
            return x.cuda()
        self.has, self.keys = holds(sets), holds([c['keys'] for c in cards])
        self.all, self.of, self.asked = self.has @ self.weights, torch.tensor([n for n, _, _ in self.lines]).cuda(), torch.tensor([a for _, _, a in self.lines]).cuda()
        longest = max(len(bare(t)) for _, t, _ in self.lines)
        self.means = torch.stack([self.meaning(w) for w in words])
        self.which = torch.tensor([[at[w] for w in bare(t)] + [0] * (longest - len(bare(t))) for _, t, _ in self.lines]).cuda()
        self.weigh = torch.tensor([[self.rare.get(alike(w), 3.0) for w in bare(t)] + [0.0] * (longest - len(bare(t))) for _, t, _ in self.lines]).cuda()
        self.same, self.like = defaultdict(list), defaultdict(list)
        for i, (_, t, _) in enumerate(self.lines): self.same[frozenset(bare(t))].append(i), self.like[sets[i]].append(i)
    def meaning(self, w):
        if w not in self.known:
            x = self.embed[self.numbers(w)].mean(0)
            self.known[w] = x / x.norm()
        return self.known[w]
    def __call__(self, question, itself=True, most=MOST):
        """[(card, the known questions most like this one, how well it fits)]. itself: also by this very question, should the cards have it. (Not for training: it would learn to trust that.)"""
        k, words = set(), bare(question)
        if not words: return []
        for w in alikes(question):
            if w not in self.rare and len(w) >= 5: w = min((v for v in self.rare if len(v) >= 4 and slip(w, v)), key=self.rare.get, default=w)
            k.add(w)
        whole, i = sum(self.rare.get(w, 3.0) for w in k) or 1, [self.at[w] for w in k if w in self.at]
        both, by = self.has[:, i] @ self.weights[i], torch.tensor([self.rare.get(alike(w), 3.0) for w in words]).cuda()
        share = both / (whole + self.all - both) * self.asked
        like = (torch.stack([self.meaning(w) for w in words]) @ self.means.T)[:, self.which].masked_fill((self.weigh == 0)[None], -1)
        means = (like.max(2).values * by[:, None]).sum(0) / by.sum() + 0.5 * (like.max(0).values * self.weigh).sum(1) / self.weigh.sum(1)
        if not itself: means[self.same.get(frozenset(words), [])] = 0; share[self.like.get(frozenset(k), [])] = 0
        best = lambda x: torch.zeros(self.count).cuda().scatter_reduce(0, self.of, x, 'amax', include_self=True)
        points, found = (best(means) + best(share) + 0.5 * best(both * ~self.asked) / whole + self.keys[:, i] @ self.weights[i] / whole).tolist(), []
        means, share = means.tolist(), share.tolist()
        hidden = set() if itself else set(self.like.get(frozenset(k), []))
        first = sorted(range(self.count), key=lambda n: -points[n])[:most]
        known = {n: [] for n in first}
        for i, (n, t, asked) in enumerate(self.lines):
            if asked and n in known and means[i] > 0 and i not in hidden: known[n].append((-means[i] - share[i], i, t))
        return [(n, [t for *_, t in sorted(known[n])[:KNOWN]], points[n]) for n in first if points[n] > 0]


class Judge(torch.nn.Module):
    def __init__(self, folder):
        super().__init__()
        w = load_file(os.path.join(folder, 'model.safetensors'))
        self.bert = BertModel(BertConfig.from_pretrained(folder))
        self.bert.load_state_dict({k[5:]: v for k, v in w.items() if k.startswith('bert.') and 'position_ids' not in k})
        self.fits, self.kind, self.found, self.drop = torch.nn.Linear(128, 1), torch.nn.Linear(128, 3), torch.nn.Linear(3, 1), torch.nn.Dropout(0.1)
        self.fits.weight.data, self.fits.bias.data = w['classifier.weight'].clone(), w['classifier.bias'].clone()
        torch.nn.init.zeros_(self.found.weight), torch.nn.init.zeros_(self.found.bias)
    def forward(self, pairs, found):
        x = self.drop(self.bert(**pairs).pooler_output)
        return (self.fits(x) + self.found(found))[:, 0], self.kind(x)


def main(folder, out, rounds):
    torch.manual_seed(6)
    words = BertWordPieceTokenizer(os.path.join(folder, 'vocab.txt'), lowercase=True)
    numbers = lambda text: words.encode(text, add_special_tokens=False).ids
    cards, model = read_cards(os.path.join(HERE, '../../src/mother')), Judge(folder).cuda()

    tests, own = [], set() # question, the right cards, yes or no, whether it is one of the cards' own
    for line in open(os.path.join(HERE, 'training_test.tsv'), encoding='utf8'):
        if line.startswith('#'): continue
        q, right, *is_ = line.rstrip('\n').split('|') if '|=' in line else re.match(r'([^|]*)\|(.*?)(?:\|([yn]?))?$', line.rstrip('\n')).groups(default='')
        if right.startswith('='): own.add(q)
        tests.append((q, set() if right == '0' else {n for n, c in enumerate(cards) if (c['text'] == right[1:] if right.startswith('=') else re.search(right, c['text']))},
                      {'y': 'yes', 'n': 'no'}.get(is_[0] if is_ else '', 'open'), right.startswith('=')))
    since, near = time.time(), Near(cards, model.bert.embeddings.word_embeddings.weight.detach(), numbers, own)
    tests = [(*t, near(t[0])) for t in tests]
    pairs = BertWordPieceTokenizer(os.path.join(folder, 'vocab.txt'), lowercase=True)
    pairs.enable_truncation(128), pairs.enable_padding()

    def shown(asked): # [(question, [(card, known questions, points)])]
        x, found = pairs.encode_batch([(q, ' / '.join([cards[n]['text'], *known])) for q, c in asked for n, known, _ in c]), []
        for _, c in asked: # how well each was found, how much better than the next one, and its place by tens, as in mind.cpp
            points = sorted((p for *_, p in c), reverse=True)
            found += [(p, p - (points[0] if p < points[0] or len(points) < 2 else points[1]), points.index(p) / 10) for *_, p in c]
        return {to: torch.tensor([getattr(e, of) for e in x]).cuda() for to, of in (('input_ids', 'ids'), ('token_type_ids', 'type_ids'), ('attention_mask', 'attention_mask'))}, torch.tensor(found).cuda()

    def measure():
        model.eval()
        for name, part in (("the cards' own", [t for t in tests if t[3]]), ('by hand', [t for t in tests if not t[3]])):
            right = said_no = asked = polar = polar_right = 0
            for q, wanted, is_, _, c in part:
                with torch.no_grad(): fits, kind = model(*shown([(q, c)])) if c else (torch.tensor([-1.0]), None)
                b = int(fits.argmax())
                picked = float(fits[b]) > 0
                if not wanted: said_no += not picked; continue
                good = picked and c[b][0] in wanted
                asked, right = asked + 1, right + good
                if good and is_ != 'open': polar, polar_right = polar + 1, polar_right + (('open', 'yes', 'no')[int(kind[b].argmax())] == is_)
            within = sum(bool(t[1] & {n for n, *_ in t[4]}) for t in part)
            print('  %s: %d of %d right (among the ten: %d)' % (name, right, asked, within) +
                  ('; %d of %d declined that have no answer; yes or no right in %d of %d' % (said_no, len(part) - asked, polar_right, polar) if len(part) > asked else ''), flush=True)
        model.train()

    if rounds:
        never = {alikes(q) for q, *_ in tests}
        ask = [(q, n, 'open') for n, c in enumerate(cards) for q in c['asked'] if q not in own and not YES_OR_NO.match(q)]
        where, all_ = {c['text']: n for n, c in enumerate(cards)}, []
        for line in open(os.path.join(HERE, 'training.jsonl'), encoding='utf8'):
            d = json.loads(line)
            if d['card'] is None or d['card'] in where: ask += [(q, where.get(d['card'], -1), is_) for is_ in ('open', 'yes', 'no') for q in d.get(is_, [])]
            all_ += [q for is_ in ('open', 'yes', 'no') for q in d.get(is_, [])]
        os.makedirs(out, exist_ok=True)
        with open(os.path.join(out, 'questions.txt'), 'w', encoding='utf8') as f: f.write('\n'.join(all_) + '\n')
        ask = [(*a, near(a[0], itself=False, most=2 * MOST)) for a in ask if alikes(a[0]) not in never]
        r, steps, todo, loss = random.Random(6), int(len(ask) * rounds / BATCH), [], 0
        best = torch.optim.AdamW(model.parameters(), lr=RATE, weight_decay=0.01)
        print('%d questions, %d of them without an answer, %d steps; found their sentences in %d s' % (len(ask), sum(a[1] < 0 for a in ask), steps, time.time() - since), flush=True)
        def mistyped(q):
            i, x = r.randrange(1, len(q) - 1), r.random()
            return q[:i] + (q[i + 1:] if x < .4 else q[i + 1] + q[i] + q[i + 2:] if x < .7 else r.choice('abcdefghijklmnopqrstuvwxyz') + q[i + 1:])
        since = time.time()
        for step in range(steps):
            if len(todo) < BATCH: todo += r.sample(ask, len(ask))
            these, todo, rows, right, kinds, begin = todo[:BATCH], todo[BATCH:], [], [], [], 0
            for q, n, is_, found in these:
                c = [x for x in found if x[0] != n]
                if r.random() < .3: r.shuffle(c)
                c = c[:MOST - 1]
                if n >= 0 and r.random() >= .06: # (else the right one is missing)
                    known = cards[n]['asked']
                    c.append(next((x for x in found if x[0] == n), (n, [t for t in r.sample(known, min(2, len(known))) if t != q], min([p for *_, p in found] or [0]))))
                    right.append(len(c)), kinds.append((begin + len(c) - 1, ('open', 'yes', 'no').index(is_)))
                else: right.append(0)
                if (x := r.randrange(len(cards))) != n: c.append((x, [], 0.0)) # and one that has nothing to do with it
                rows.append((mistyped(q) if len(q) > 5 and r.random() < .15 else q, c))
                begin += len(c)
            for g in best.param_groups: g['lr'] = RATE * min(1, (step + 1) / 100) * (0.05 + 0.475 * (1 + math.cos(math.pi * step / steps)))
            with torch.autocast('cuda', torch.bfloat16): fits, kind = model(*shown(rows))
            table = torch.full((BATCH, 1 + max(len(c) for _, c in rows)), -1e4).cuda()
            table[:, 0] = 0 # none of them
            at = torch.tensor([(i, j + 1) for i, (_, c) in enumerate(rows) for j in range(len(c))]).cuda()
            off = torch.nn.functional.cross_entropy(table.index_put((at[:, 0], at[:, 1]), fits.float()), torch.tensor(right).cuda())
            if kinds: off = off + 0.5 * torch.nn.functional.cross_entropy(kind[[i for i, _ in kinds]].float(), torch.tensor([k for _, k in kinds]).cuda())
            off.backward()
            torch.nn.utils.clip_grad_norm_(model.parameters(), 1.0)
            best.step(), best.zero_grad(set_to_none=True)
            loss += off.item()
            if (step + 1) % 500 == 0: print('step %d, loss %.3f, %d s' % (step + 1, loss / 500, time.time() - since), flush=True); loss = 0
        save_file({k: v.contiguous().cpu() for k, v in model.state_dict().items()}, os.path.join(out, 'model.safetensors'))
    measure()


if __name__ == '__main__':
    if len(sys.argv) < 3: sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2], float(sys.argv[3]) if len(sys.argv) > 3 else 12)
