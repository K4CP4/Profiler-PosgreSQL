"""Wspólne elementy raportów PDF (report.py i overhead.py): strona tekstowa, z tabelą i z obrazami.

Strony są w formacie A4 pionowo; każda ma nagłówek z nazwą raportu i numer strony na dole.
Używany jest tylko matplotlib (PdfPages) z domyślną czcionką DejaVu Sans, która ma polskie znaki.
"""

from __future__ import annotations

import textwrap
from pathlib import Path

import matplotlib.image as mpimg
from matplotlib.backends.backend_pdf import PdfPages
from matplotlib.figure import Figure
from matplotlib.lines import Line2D

PAGE_W, PAGE_H = 8.27, 11.69  # A4 w calach
LEFT, WIDTH = 0.07, 0.86  # lewy margines i szerokość treści (ułamki szerokości strony)
TOP, BOTTOM = 0.90, 0.05  # zakres wysokości strony dostępny dla treści
ROWS_PER_PAGE = 24  # dłuższe tabele są dzielone na kilka stron


class Pdf:
    """Raport PDF składany ze stron: `with Pdf(ścieżka, tytuł) as pdf: pdf.text_page(...)`."""

    def __init__(self, path: Path, title: str):
        path.parent.mkdir(parents=True, exist_ok=True)
        self.title = title
        self.pages = 0
        self._pdf = PdfPages(path)

    def __enter__(self) -> "Pdf":
        return self

    def __exit__(self, *exc) -> None:
        self._pdf.close()

    def _new_page(self, heading: str) -> Figure:
        self.pages += 1
        fig = Figure(figsize=(PAGE_W, PAGE_H))
        fig.text(LEFT, 0.975, self.title, fontsize=8, color="gray")
        fig.add_artist(Line2D([LEFT, LEFT + WIDTH], [0.968, 0.968], color="gray", linewidth=0.5))
        fig.text(LEFT, 0.935, heading, fontsize=13, fontweight="bold")
        fig.text(0.5, 0.02, f"Strona {self.pages}", fontsize=8, color="gray", ha="center")
        return fig

    def text_page(self, heading: str, lines: list[str]) -> None:
        """Strona z tekstem; wiersze zaczynające się od „- ” to wypunktowania, pusty wiersz daje odstęp."""
        fig = self._new_page(heading)
        y = TOP
        for line in lines:
            indent = "    " if line.startswith("- ") else ""
            for part in textwrap.wrap(line, 95, subsequent_indent=indent) or [""]:
                fig.text(LEFT, y, part, fontsize=9, va="top")
                y -= 0.019
        self._pdf.savefig(fig)

    def table_page(self, heading: str, header: list[str], rows: list[list[str]], widths: list[float],
                   images: list[Path] = ()) -> None:  # fmt: skip
        """Tabela (kolumny o względnych szerokościach `widths`) i pod nią obrazy; długa tabela idzie na kilka stron."""
        for start in range(0, max(len(rows), 1), ROWS_PER_PAGE):
            chunk = rows[start : start + ROWS_PER_PAGE]
            fig = self._new_page(heading if start == 0 else f"{heading} (cd.)")
            height = 0.022 * (len(chunk) + 1)
            ax = fig.add_axes([LEFT, TOP - height, WIDTH, height])
            ax.axis("off")
            table = ax.table(
                cellText=chunk, colLabels=header, colWidths=[w / sum(widths) for w in widths],
                bbox=[0, 0, 1, 1], cellLoc="center",
            )  # fmt: skip
            table.auto_set_font_size(False)
            table.set_fontsize(7)
            for (row, _), cell in table.get_celld().items():
                cell.set_linewidth(0.4)
                if row == 0:
                    cell.set_facecolor("#e0e0e0")
                    cell.set_text_props(fontweight="bold")
            if start + ROWS_PER_PAGE >= len(rows):
                _place_images(fig, images, TOP - height - 0.02)
            self._pdf.savefig(fig)

    def image_page(self, heading: str, images: list[Path]) -> None:
        fig = self._new_page(heading)
        _place_images(fig, images, TOP)
        self._pdf.savefig(fig)


def _place_images(fig: Figure, images: list[Path], top: float) -> None:
    """Układa obrazy jeden pod drugim na szerokość treści; w razie potrzeby zmniejsza je, by się zmieściły."""
    pictures = [mpimg.imread(path) for path in images]
    # wysokość obrazu jako ułamek wysokości strony przy szerokości WIDTH
    heights = [WIDTH * PAGE_W / PAGE_H * p.shape[0] / p.shape[1] for p in pictures]
    scale = min(1.0, (top - BOTTOM) / (sum(heights) + 0.01 * len(heights))) if pictures else 1.0
    for picture, height in zip(pictures, heights):
        width = WIDTH * scale
        ax = fig.add_axes([LEFT + (WIDTH - width) / 2, top - height * scale, width, height * scale])
        ax.imshow(picture)
        ax.axis("off")
        top -= height * scale + 0.01
