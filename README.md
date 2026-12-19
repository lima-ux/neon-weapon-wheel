# Neon Weapon Wheel

A cleaner look for GTA VI's own weapon wheel, in two styles you can choose between.

**Ring (default):**

![Ring style](screenshots/neon-weapon-wheel-1-weapon-selected.png)

- The wheel becomes a ring of eight rounded slices with thin gaps between them.
- **Selected slot:** a soft pink slice that fades to light blue towards the centre, with a glowing neon pink edge.
- **Other slots:** dark, see-through slices.
- **Marks:** soft glows along the slice edge.
  - cyan on the outer edge: the weapon in your hand;
  - yellow on the inner edge: rare weapons;
  - teal on the inner edge: personal weapons.
- **Empty slots:** a thin cross.
- Both wheels get the ring: the weapon wheel on foot and the trunk wheel.

**Cards, inspired by the GTA V wheel:**

![Cards style](screenshots/neon-weapon-wheel-4-cards.png)

- **Selected weapon:** a soft pink-to-cyan card with a thin neon edge.
- **Other slots:** dark, see-through cards with no border.
- **Fewer extras:** no dark ammo bar and no blur boxes, and the guide ring is fainter.
- **Kept on purpose:** the yellow glow for rare weapons and the teal glow for personal ones.
- **Weapon in hand:** marked with a soft cyan glow.

Only the look changes. The wheel is still the game's own: the same controls, tabs, items, ammo counts, stats panel and animations.

**This mod contains no game files.** On first launch, the plugin reads the style catalog from *your* `data.rpf` and applies its changes to that copy. It edits the wheel layout in memory while the game runs, and checks every game file by SHA-256 first. If anything differs from what it expects (another game version, another mod), it leaves the game's look alone.

## Requirements

- GTA VI **1.0.2.1** on PC through a port that runs **VISE** plugins (tested on Vodka 0.5.5 and 0.8.1; the ring style on 0.5.5).
- **VISE 0.7.1 or newer**, including `vise-vfs.asi` (it ships with VISE).

## Install

1. Copy `NeonWeaponWheel.asi` into the `plugins` folder of your port, next to `vise-vfs.asi` (for Vodka: `target\release\plugins`).
2. Start the game.

On first launch the plugin creates `mods\platform\data\ui\styles_catalog.zmt`, which holds the colours. If the wheel keeps the game's colours on that first launch, restart the game once.

## Choose the style

The plugin writes `plugins\NeonWeaponWheel.ini` on first launch:

```ini
[Wheel]
style=ring
```

Set `style=cards` for the cards, or `style=ring` for the ring. The change applies at the next game start.

## Uninstall

Delete these files:

- `plugins\NeonWeaponWheel.asi`
- `plugins\NeonWeaponWheel.ini`
- `plugins\NeonWeaponWheel.log`
- `mods\platform\data\ui\styles_catalog.zmt`

## Compatibility

- **Other style-catalog mods:** if another mod already replaces `styles_catalog.zmt`, this plugin does not touch it. The cards then keep that mod's colours, but the rest of the look still applies.
- **Other weapon-wheel layout mods:** these conflict with this mod.
- **Load order:** the file name must sort before `vise-vfs.asi`, because VISE loads plugins in name order. Don't rename it to something starting with `w` to `z`.

## Logs

The plugin writes `plugins\NeonWeaponWheel.log`, and its lines also appear in `vise.log` as `Neon Weapon Wheel: ...`.

## Build from source

You need Visual Studio Build Tools (C++) and the VISE SDK. Run `build.cmd` in `src`. To check the edits offline against the Python reference tools, use `test_core.cpp`.

---

# Neon Weapon Wheel (Português)

Um visual mais limpo para a roda de armas do próprio GTA VI, em dois estilos à sua escolha.

**Anel (padrão):**

![Estilo anel](screenshots/neon-weapon-wheel-1-weapon-selected.png)

- A roda vira um anel de oito fatias com cantos arredondados e um espaço fino entre elas.
- **Espaço selecionado:** fatia rosa-clara que passa para azul-claro perto do centro, com borda neon rosa brilhante.
- **Outros espaços:** fatias escuras e transparentes.
- **Marcas:** brilhos suaves na borda da fatia.
  - ciano na borda de fora: a arma na mão;
  - amarelo na borda de dentro: armas raras;
  - verde-água na borda de dentro: armas pessoais.
- **Espaços vazios:** uma cruz fina.
- As duas rodas ficam em anel: a de armas a pé e a do porta-malas.

**Cards, inspirado na roda do GTA V:**

![Estilo cards](screenshots/neon-weapon-wheel-4-cards.png)

- **Arma selecionada:** card rosa-claro passando para ciano, com borda neon fina.
- **Outros espaços:** cards escuros e transparentes, sem borda.
- **Menos enfeites:** sem a barra escura da munição e sem os quadros borrados, e a linha-guia ficou mais suave.
- **Mantidos de propósito:** o brilho amarelo das armas raras e o verde-água das armas pessoais.
- **Arma na mão:** marcada com um brilho ciano suave.

Só o visual muda. A roda continua sendo a do jogo, com os mesmos controles, abas, itens, munição, painel de atributos e animações.

**O mod não traz nenhum arquivo do jogo.** Na primeira vez, o plugin lê o catálogo de estilos do *seu* `data.rpf` e aplica as mudanças nessa cópia. O layout da roda ele edita na memória enquanto o jogo roda. Antes de mexer, ele confere cada arquivo pelo SHA-256: se algo for diferente do esperado (outra versão do jogo, outro mod), deixa o visual do jogo como está.

## Requisitos

- GTA VI **1.0.2.1** no PC, por um port que rode plugins do **VISE** (testado no Vodka 0.5.5 e 0.8.1; o estilo anel no 0.5.5).
- **VISE 0.7.1 ou mais novo**, com o `vise-vfs.asi` (ele vem junto com o VISE).

## Instalação

1. Copie `NeonWeaponWheel.asi` para a pasta `plugins` do seu port, junto do `vise-vfs.asi` (no Vodka: `target\release\plugins`).
2. Abra o jogo.

Na primeira vez, o plugin cria o `mods\platform\data\ui\styles_catalog.zmt`, que guarda as cores. Se nessa primeira vez a roda continuar com as cores do jogo, reinicie o jogo uma vez.

## Escolher o estilo

Na primeira vez, o plugin cria o `plugins\NeonWeaponWheel.ini`:

```ini
[Wheel]
style=ring
```

Use `style=cards` para os cards, ou `style=ring` para o anel. A troca vale na próxima vez que o jogo abrir.

## Desinstalação

Apague estes arquivos:

- `plugins\NeonWeaponWheel.asi`
- `plugins\NeonWeaponWheel.ini`
- `plugins\NeonWeaponWheel.log`
- `mods\platform\data\ui\styles_catalog.zmt`
