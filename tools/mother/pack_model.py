#!/usr/bin/env python3
"""MU-TH-UR's model as src/mother/model.cpp reads it:   python3 pack_model.py <the model's folder> <model.safetensors> <questions> <out folder>

The folder is that of cross-encoder/ms-marco-TinyBERT-L2-v2 (Apache License 2.0), for its vocab.txt; the second file is what it has become by training. `questions` has a question
a line, all that it was trained with: how often a word is in them tells what a mistyped one was meant to be. Needs numpy. Out come model.bin (18 MB) and words.bin (0.3 MB)."""
import collections, json, os, re, struct, sys
import numpy as np


def tensors(path):
    size, = struct.unpack('<Q', open(path, 'rb').read(8))
    all_ = np.memmap(path, 'u1', 'r')
    names = json.loads(bytes(all_[8:8 + size]))
    def read(name):
        is_ = names[name]
        if is_['dtype'] != 'F32': raise SystemExit('weights of a kind this does not know: ' + is_['dtype'])
        begin, end = is_['data_offsets']
        return all_[8 + size + begin:8 + size + end].view('<f4').reshape(is_['shape'])
    return read


def model(path, to):
    read, layers = tensors(path), 2
    with open(to, 'wb') as f:
        def write(name): f.write(read(name).astype('<f4').tobytes())
        def dense(name): f.write(read(name + '.weight').T.astype('<f4').tobytes()), write(name + '.bias') # (the weights of each input side by side)
        def norm(name): write(name + '.weight'), write(name + '.bias')
        e = 'bert.embeddings.'
        words, wide = read(e + 'word_embeddings.weight').shape
        f.write(struct.pack('<8i', 0x3142544D, words, wide, read('bert.encoder.layer.0.intermediate.dense.weight').shape[0], layers, wide // 64, read(e + 'position_embeddings.weight').shape[0], 0))
        for n in ('word', 'position', 'token_type'): write(e + n + '_embeddings.weight')
        norm(e + 'LayerNorm')
        for i in range(layers):
            p = 'bert.encoder.layer.%d.' % i
            for n in ('self.query', 'self.key', 'self.value', 'output.dense'): dense(p + 'attention.' + n)
            norm(p + 'attention.output.LayerNorm'), dense(p + 'intermediate.dense'), dense(p + 'output.dense'), norm(p + 'output.LayerNorm')
        for n in ('bert.pooler.dense', 'fits', 'kind', 'found'): dense(n)


def words(vocab, questions, to):
    all_ = [l.rstrip('\n') for l in open(vocab, encoding='utf8')]
    count = collections.Counter()
    for q in open(questions, encoding='utf8'): count.update(set(re.findall('[a-z]+', q.lower().replace("'", ''))))
    often = {w: n for w, n in sorted(count.items()) if n > 2}
    with open(to, 'wb') as f:
        f.write(struct.pack('<3I', 0x3157544D, len(all_), len(often)))
        for w in all_: b = w.encode(); f.write(bytes([len(b)]) + b)
        for w, n in often.items(): f.write(bytes([len(w)]) + w.encode() + struct.pack('<I', n))


if __name__ == '__main__':
    if len(sys.argv) != 5: raise SystemExit(__doc__)
    folder, trained, questions, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    model(trained, os.path.join(out, 'model.bin')), words(os.path.join(folder, 'vocab.txt'), questions, os.path.join(out, 'words.bin'))
    for n in ('model.bin', 'words.bin'): print('%s: %d bytes' % (n, os.path.getsize(os.path.join(out, n))))
