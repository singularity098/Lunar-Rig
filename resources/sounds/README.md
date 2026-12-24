# The Sampler's built-in sounds

The sounds the Sampler comes with ("Included" in its browser; a new Sampler starts with Nyan), 16-bit mono FLAC at
44.1 kHz, each cut to the sound itself and brought to about the same loudness by `tools/prepare_sampler_sounds.py`. Nyan
and Nya, which are sung, are also put on one steady note, so a melody is in tune. The build embeds every `.flac` here
(`cmake/EmbedNams.cmake`); the plugin finds them at `builtin:/Sounds/<file name>`, so **never rename or remove one that
has shipped**.

Every recording is from https://freesound.org, released under CC0 1.0 (public domain):

| Sound | Recording | By | Freesound id |
| --- | --- | --- | --- |
| Burp | Burp 7 | tehteho | 399758 |
| Cat | Cat Meow1 | steffcaffrey | 262312 |
| Cat 2 | Mjau1 | Andreas.Mustola | 338275 |
| Clown Horn | Clown Horn 1 1 | Joao_Janz | 482657 |
| Cow | Cow - Moo 6 - 96kHz | JarredGibb | 233133 |
| Dog | Pug Woof 1 | RICHERlandTV | 273689 |
| Duck | quack | Reitanna | 242664 |
| Goat | Goat Sound 2 | Erokia | 188182 |
| Jaw Harp | mouth harp 15 | strangehorizon | 626482 |
| Kazoo | kazoo tin | Saltbearer | 506307 |
| Kitten | Little cat meowing | slv1 | 461551 |
| Mouth Pop | Mouth pop | jcallison | 258269 |
| Nya | Nya | Mike_bes | 336012 |
| Nyan | "Nya!" Cute Anime Neko (Cat Girl) Voice Sound Effect [Voiced By DarkNightPrincess] | DarkNightPrincess | 625317 |
| Puppy | 15-PerritoGuauTierno | Caap | 427167 |
| Rooster | Rooster Crow 1 | BenjaminNelan | 435508 |
| Rubber Chicken | Rubber chicken | mixmasterdylan | 521706 |
| Squeaky Toy | Squeaky Toy 2 | arc241 | 448817 |
