"""Рисунки для отчёта: схема, фактор использования, скорость.
Скорость - минимум по независимым запускам results/run1..5: посторонняя
нагрузка и неудачное размещение страниц в кэше время только увеличивают."""
import csv
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle

RUNS = [f"results/run{i}" for i in range(1, 6)]
COLOR = {"pow2": "#D9730D", "buddy": "#2E5FA3"}
NAME = {"pow2": "блоки 2ⁿ", "buddy": "двойники"}


def rows(path):
    with open(path, encoding="utf-8") as f:
        return list(csv.DictReader(f))


def speed():
    """{(размер, аллокатор): {столбец: минимум по запускам}}"""
    runs = [rows(r + "/speed.csv") for r in RUNS]
    out = {}
    for same in zip(*runs):
        key = (int(same[0]["size"]), same[0]["allocator"])
        out[key] = {c: min(float(r[c]) for r in same)
                    for c in same[0] if c not in ("size", "allocator")}
    return out


def plot_util():
    data = rows(RUNS[0] + "/util.csv")
    dists = list(dict.fromkeys(r["dist"] for r in data))
    ru = {"2^n": "ровно 2ⁿ", "2^n+1": "2ⁿ + 1", "uniform 1..256": "1-256",
          "uniform 1..4096": "1-4096", "log 16..4096": "лог. 16-4096"}
    fig, axes = plt.subplots(1, 2, figsize=(10, 3.8), sharey=True)
    for ax, col, title in ((axes[0], "fill", "Заполнение до первого отказа"),
                           (axes[1], "steady", "После 3 млн замен блоков")):
        for i, a in enumerate(("pow2", "buddy")):
            v = [float(r[col]) * 100 for r in data if r["allocator"] == a]
            x = [k + (i - 0.5) * 0.38 for k in range(len(v))]
            ax.bar(x, v, 0.36, color=COLOR[a], label=NAME[a])
            for xx, vv in zip(x, v):
                ax.text(xx, vv + 1, f"{vv:.0f}", ha="center", fontsize=8)
        ax.set_xticks(range(len(dists)), [ru[d] for d in dists], fontsize=8)
        ax.set_title(title, fontsize=10)
        ax.set_xlabel("размеры запросов, байт")
        ax.set_ylim(0, 110)
        ax.spines[["top", "right"]].set_visible(False)
    axes[0].set_ylabel("запрошено / размер области, %")
    axes[1].legend(fontsize=8, frameon=False, loc="upper right")
    fig.tight_layout()
    fig.savefig("img/util.png", dpi=170)


def plot_speed():
    data = speed()
    sizes = sorted({s for s, _ in data})
    fig, axes = plt.subplots(2, 2, figsize=(10, 6.4), sharex=True)
    panels = (("alloc_warm", "Выделение, список перемешан"),
              ("alloc_seq", "Выделение, список по порядку адресов"),
              ("free", "Освобождение в случайном порядке"),
              ("pair", "Пара alloc + free в пустой области"))
    for ax, (col, title) in zip(axes.flat, panels):
        for a in ("pow2", "buddy"):
            ax.plot(sizes, [data[s, a][col] for s in sizes], marker="o",
                    ms=4, color=COLOR[a], label=NAME[a])
        ax.set_xscale("log", base=2)
        ax.set_xticks([16, 64, 256, 1024, 4096, 16384, 65536],
                      ["16", "64", "256", "1К", "4К", "16К", "64К"])
        ax.set_ylim(0)
        ax.set_title(title, fontsize=10)
        ax.set_ylabel("нс на операцию")
        ax.grid(alpha=0.25)
        ax.spines[["top", "right"]].set_visible(False)
    for ax in axes[1]:
        ax.set_xlabel("размер запроса, байт")
    axes[0][0].legend(fontsize=9, frameon=False)
    fig.tight_layout()
    fig.savefig("img/speed.png", dpi=170)


def plot_scheme():
    fig, (top, low) = plt.subplots(2, 1, figsize=(10, 6))
    grey, light = "#D5D5D5", "#F4F4F4"

    def box(ax, x, y, w, text, color, h=0.8, size=8):
        ax.add_patch(Rectangle((x, y), w, h, fc=color, ec="#444444", lw=0.8))
        ax.text(x + w / 2, y + h / 2, text, ha="center", va="center",
                fontsize=size)

    top.set_title("Блоки 2ⁿ: запрос 100 байт", loc="left", fontsize=10)
    for y, n, free in ((2.6, 64, 3), (1.4, 128, 2), (0.2, 256, 0)):
        box(top, 0, y, 1.6, f"список {n}", light)
        for i in range(free):
            x = 2.4 + i * 1.7
            taken = n == 128 and i == 0
            box(top, x, y, 1.1, f"{n}", "#F3C9A5" if taken else grey)
            top.annotate("", (x, y + 0.4), (x - (0.8 if i == 0 else 0.6),
                         y + 0.4), arrowprops={"arrowstyle": "->", "lw": 0.8})
        if not free:
            top.text(2.4, y + 0.4, "пусто: взять новую страницу и нарезать",
                     va="center", fontsize=8)
    top.text(8.2, 3.05, "100 + 16 = 116, нужен блок 128", fontsize=9)
    box(top, 8.2, 1.4, 1.2, "заголовок\n16", "#F3C9A5", size=7)
    box(top, 9.4, 1.4, 4.2, "данные 100", "#FBE9DA")
    box(top, 13.6, 1.4, 1.0, "12", grey)
    top.text(8.2, 0.95, "заголовок: next, k, метка; 12 байт теряются",
             fontsize=8)

    low.set_title("Двойники: запрос 100 байт из блока 1024", loc="left",
                  fontsize=10)
    levels = [[(1024, 0)], [(512, 1), (512, 0)],
              [(256, 1), (256, 0)], [(128, 2), (128, 0)]]
    y = 3.6
    for depth, level in enumerate(levels):
        x = 0
        for n, state in level:
            w = n / 1024 * 8
            box(low, x, y, w, str(n),
                "#A9C3E6" if state == 2 else light if state else grey)
            x += w
        y -= 1.1
    low.text(8.4, 3.8, "свободен целиком", fontsize=9)
    low.text(8.4, 2.7, "правая половина 512 в списке 512", fontsize=9)
    low.text(8.4, 1.6, "правая половина 256 в списке 256", fontsize=9)
    low.text(8.4, 0.5, "128 выдан (100 байт, 28 теряются), второй в списке 128",
             fontsize=9)
    low.text(0, -0.35, "адрес двойника = смещение XOR размер; при free "
             "слияние идёт снизу вверх, пока двойник свободен", fontsize=9)
    for ax, lim in ((top, (0, 3.6)), (low, (-0.5, 4.5))):
        ax.set_xlim(-0.1, 15)
        ax.set_ylim(*lim)
        ax.axis("off")
    fig.tight_layout()
    fig.savefig("img/scheme.png", dpi=170)


if __name__ == "__main__":
    plot_scheme()
    plot_util()
    plot_speed()
    print("img/scheme.png, img/util.png, img/speed.png")
