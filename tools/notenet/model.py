# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The note network (src/engine/dsp/NoteNet.hpp runs it): every note A0 to E6 looks at the same places of the features
against its own pitch (its harmonics in the four spectra, its period), with the same weights, so what's learnt for one note
holds for all. Then it looks at the notes around it (whose harmonic could it be?), remembers (a GRU a note), looks around
again, and says whether it sounds, whether it was just picked, and how much it is the one a single voice should play."""
import torch
from torch import nn
import torch.nn.functional as F

NOTES, BINS, SPECTRA, GLOBALS = 68, 270, 4, 8
HARMONICS = [-36, 0, 36, 57, 72, 84, 93, 101, 108]      # bins from a note: half its frequency, itself, twice... 8 times
AROUND = [-36, -31, -28, -24, -19, -16, -12, -7, -5, -4, -3, -2, -1, 1, 2, 3, 4, 5, 7, 12, 16, 19, 24, 28, 31, 36]      # semitones
LOW, HIGH = 37, 109                                      # room below and above the axis for the harmonics
PER_NOTE = SPECTRA * len(HARMONICS) * 3 + 4 + GLOBALS + 2


class NoteNet(nn.Module):
    def __init__(self, wide=40, narrow=12, state=40, narrow2=8, last=32):
        super().__init__()
        self.sizes = (wide, narrow, state, narrow2, last)
        self.look = nn.Linear(PER_NOTE, wide)
        self.tell = nn.Linear(wide, narrow)
        self.mix = nn.Linear(wide + narrow * (len(AROUND) + 1), state)
        self.gru = nn.GRU(state, state, batch_first=True)
        self.tell2 = nn.Linear(state, narrow2)
        self.mix2 = nn.Linear(state + narrow2 * (len(AROUND) + 1), last)
        self.out = nn.Linear(last, 3)
        self.none = nn.Linear(narrow2 + GLOBALS, 1)
        at = torch.arange(NOTES)[:, None] * 3 + 1 + torch.tensor([h + d for h in HARMONICS for d in (-1, 0, 1)])[None]
        self.register_buffer("places", (at + LOW).reshape(-1), persistent=False)
        cells = [(s * 3 + (h + 1 + d) % 3) * 49 + (h + 1 + d) // 3 + 12 for s in range(SPECTRA) for h in HARMONICS for d in (-1, 0, 1)]
        self.register_buffer("cells", torch.tensor(cells + [(12 + d) * 49 + 12 for d in range(3)] + [13 * 49]), persistent=False)
        self.register_buffer("offsets", torch.tensor(AROUND) + 36, persistent=False)
        p = torch.arange(NOTES)
        self.register_buffer("period", torch.stack([3 * p, 3 * p + 1, 3 * p + 2, 3 * p + 1 - 36], 1).reshape(-1), persistent=False)
        self.register_buffer("pitch", torch.stack([p / 34. - 1, (p / 34. - 1) ** 2], 1), persistent=False)
        self.register_buffer("around", (p[:, None] + torch.tensor(AROUND)[None] + 36).reshape(-1), persistent=False)

    def see(self, x):
        """What each note sees: (B, T, NOTES, PER_NOTE)"""
        B, T, _ = x.shape
        s = F.pad(x[..., :SPECTRA * BINS].reshape(B, T, SPECTRA, BINS), (LOW, HIGH))
        s = s.index_select(3, self.places).reshape(B, T, SPECTRA, NOTES, -1).transpose(2, 3).reshape(B, T, NOTES, -1)
        q = x[..., SPECTRA * BINS:SPECTRA * BINS + 3 * NOTES]
        q = torch.where(self.period >= 0, q.index_select(2, self.period.clamp(min=0)), q.new_zeros(())).reshape(B, T, NOTES, 4)
        g = x[..., -GLOBALS:]
        return torch.cat([s, q, g[:, :, None].expand(B, T, NOTES, GLOBALS), self.pitch.expand(B, T, NOTES, 2)], 3)

    def neighbours(self, y):
        """Each note's surroundings, and the most anywhere: (B, T, NOTES, n * (len(AROUND) + 1))"""
        B, T, N, C = y.shape
        z = F.pad(y, (0, 0, 36, 36)).index_select(2, self.around).reshape(B, T, N, -1)
        return torch.cat([z, y.amax(2, keepdim=True).expand(B, T, N, C)], 3)

    def around_(self, layer, y, z, places):
        """layer(cat([y, neighbours(z)])) by a convolution over the notes (much faster to train)"""
        (B, T, N, C), k = z.shape, y.shape[3]
        w = layer.weight
        kernel = w.new_zeros(w.shape[0], C, 73).index_copy(2, places, w[:, k:k + C * len(AROUND)].reshape(-1, len(AROUND), C).transpose(1, 2))
        near = F.conv1d(z.reshape(B * T, N, C).transpose(1, 2), kernel, padding=36).transpose(1, 2).reshape(B, T, N, -1)
        return F.linear(y, w[:, :k], layer.bias) + near + F.linear(z.amax(2, keepdim=True), w[:, k + C * len(AROUND):])

    def look_(self, x):
        """look(see(x)), by a convolution"""
        B, T, _ = x.shape
        w = self.look.weight
        s = x[..., :SPECTRA * BINS].reshape(B * T, SPECTRA, BINS // 3, 3).transpose(2, 3).reshape(B * T, SPECTRA * 3, BINS // 3)
        q = F.pad(x[..., SPECTRA * BINS:SPECTRA * BINS + 3 * NOTES].reshape(B * T, NOTES, 3).transpose(1, 2), (0, BINS // 3 - NOTES))
        kernel = w.new_zeros(w.shape[0], 15 * 49).index_add(1, self.cells, w[:, :len(self.cells)]).reshape(-1, 15, 49)
        near = F.conv1d(F.pad(torch.cat([s, q], 1), (12, 36)), kernel)[..., :NOTES].transpose(1, 2).reshape(B, T, NOTES, -1)
        g = F.linear(x[..., -GLOBALS:], w[:, -GLOBALS - 2:-2], self.look.bias) + 0.
        return near + g[:, :, None] + F.linear(self.pitch, w[:, -2:])

    def forward(self, x, h=None):
        B, T, _ = x.shape
        a = F.relu(self.look_(x))
        b = F.relu(self.around_(self.mix, a, self.tell(a), self.offsets))
        c, h = self.gru(b.transpose(1, 2).reshape(B * NOTES, T, -1), h)
        c = c.reshape(B, NOTES, T, -1).transpose(1, 2)
        n = self.tell2(c)
        o = self.out(F.relu(self.around_(self.mix2, c, n, self.offsets)))
        none = self.none(torch.cat([n.amax(2), x[..., -GLOBALS:]], 2))
        return o[..., 0], o[..., 1], torch.cat([o[..., 2], none], 2), h

    def plain(self, x, h=None):
        """forward() as it's described, and as NoteNet.hpp does it"""
        B, T, _ = x.shape
        a = F.relu(self.look(self.see(x)))
        b = F.relu(self.mix(torch.cat([a, self.neighbours(self.tell(a))], 3)))
        c, h = self.gru(b.transpose(1, 2).reshape(B * NOTES, T, -1), h)
        c = c.reshape(B, NOTES, T, -1).transpose(1, 2)
        n = self.tell2(c)
        o = self.out(F.relu(self.mix2(torch.cat([c, self.neighbours(n)], 3))))
        none = self.none(torch.cat([n.amax(2), x[..., -GLOBALS:]], 2))
        return o[..., 0], o[..., 1], torch.cat([o[..., 2], none], 2), h
