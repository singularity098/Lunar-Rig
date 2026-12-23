# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Trains the note network.  python3 tools/notenet/train.py DATA OUT.pt [--steps N] [--start FROM.pt]"""
import argparse
import os
import time

import numpy as np
import torch
import torch.nn.functional as F

from model import NOTES, NoteNet

COUNT, LENGTH = 1292, 192


class Data:
    def __init__(self, folders, real_share=.35):
        self.pieces = []
        for folder, line in ((f, l) for f in folders for l in open(os.path.join(f, "index.txt"))):
            name, hops = line.split("\t")
            if int(hops) <= LENGTH + 8: continue
            x = np.memmap(os.path.join(folder, name + ".feat"), np.float16, "r").reshape(-1, COUNT)
            z = np.load(os.path.join(folder, name + ".npz"))
            self.pieces.append((name, x, z["active"], z["onset"], z["mono"]))
        w = np.array([len(p[1]) for p in self.pieces], float)
        real = np.array([p[0].startswith("real") for p in self.pieces])
        self.p = np.where(real, real_share * w / max(1, w[real].sum()), (1 - real_share) * w / max(1, w[~real].sum()))
        self.p /= self.p.sum()

    def start(self, r, n):
        """n lanes, each playing piece after piece"""
        self.lanes = [None] * n
        self.next = list(r.choice(len(self.pieces), 1 << 20, p=self.p))

    def batch(self, r):
        """The next LENGTH hops of every lane, and which lanes begin a new piece"""
        out, fresh = [[], [], [], []], []
        for k, lane in enumerate(self.lanes):
            fresh.append(lane is None)
            if lane is None:
                i = self.next.pop()
                hops = len(self.pieces[i][2])
                # (a long piece from anywhere in it, for a while)
                t = int(r.integers(0, max(1, hops - LENGTH)))  if hops > 8 * LENGTH or r.random() < .3 else int(r.integers(0, max(1, min(LENGTH, hops - LENGTH))))
                lane = [i, t, min(hops, t + 16 * LENGTH)]
            i, t, end = lane
            for j, v in enumerate(self.pieces[i][1:]): out[j].append(np.asarray(v[t:t + LENGTH]))
            self.lanes[k] = [i, t + LENGTH, end] if t + 2 * LENGTH <= end else None
        return [torch.from_numpy(np.stack(v).astype(np.float32 if k == 0 else np.int64)) for k, v in enumerate(out)], np.array(fresh)


def loss_of(net, x, a, o, m, h=None, begun=None, warm=16):
    """(the first `warm` hops of a piece only fill the memory)"""
    la, lo, lm, h = net(x, h)
    if begun is None: begun = np.ones(len(x), bool)
    a, o, m = a.clone(), o.clone(), m.clone()
    a[begun, :warm], o[begun, :warm], m[begun, :warm] = 2, 2, -1
    fresh = F.pad((a[:, 1:] == 1) & (a[:, :-1] != 1), (0, 0, 1, 0)).float()     # a note's first two hops can't be known yet
    fresh = fresh + F.pad(fresh, (0, 0, 1, 0))[:, :-1]
    wa = (a != 2).float() * (1 - .7 * fresh)
    act = F.binary_cross_entropy_with_logits(la, (a == 1).float(), wa, reduction="sum") / a[..., 0].numel()
    ons = F.binary_cross_entropy_with_logits(lo, (o == 1).float(), (o != 2).float(), reduction="sum", pos_weight=torch.tensor(2.)) / a[..., 0].numel()
    mono = F.cross_entropy(lm.reshape(-1, NOTES + 1), m.reshape(-1), ignore_index=-1)
    return act + .5 * ons + .5 * mono, act, ons, mono, h.detach()


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("data")
    p.add_argument("out")
    p.add_argument("--steps", type=int, default=6000)
    p.add_argument("--batch", type=int, default=12)
    p.add_argument("--rate", type=float, default=3e-3)
    p.add_argument("--start")
    p.add_argument("--more", nargs="*", default=[], help="more folders of data")
    p.add_argument("--threads", type=int, default=4)
    a = p.parse_args()
    torch.set_num_threads(a.threads)
    torch.manual_seed(0)
    net = NoteNet()
    with torch.no_grad():
        net.out.bias[:] = torch.tensor([-4., -5., -4.])
    if a.start: net.load_state_dict(torch.load(a.start))
    data, r = Data([a.data] + a.more), np.random.default_rng(0)
    opt = torch.optim.AdamW(net.parameters(), a.rate, weight_decay=1e-3)
    sched = torch.optim.lr_scheduler.OneCycleLR(opt, a.rate, a.steps, pct_start=.1)
    print(sum(v.numel() for v in net.parameters()), "weights,", len(data.pieces), "pieces", flush=True)
    mean = {k: v.clone() for k, v in net.state_dict().items()}       # what's saved: the weights' running average, steadier than any one step's
    t, avg, h = time.time(), np.zeros(4), None
    data.start(r, a.batch)
    for step in range(1, a.steps + 1):
        batch, begun = data.batch(r)
        if h is not None: h.reshape(1, a.batch, NOTES, -1)[:, begun] = 0
        *ls, h = loss_of(net, *batch, h, begun)
        opt.zero_grad()
        ls[0].backward()
        torch.nn.utils.clip_grad_norm_(net.parameters(), 1.)
        opt.step()
        sched.step()
        for k, v in net.state_dict().items(): mean[k].lerp_(v, max(.005, 1 / step))
        avg += [v.item() for v in ls]
        if step % 200 == 0:
            print(step, *(avg / 200).round(4), f"{time.time() - t:.0f}s", flush=True)
            avg[:] = 0
            torch.save(mean, a.out)
    torch.save(mean, a.out)
