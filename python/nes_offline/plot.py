"""SVG plots for the Python orchestration."""

from __future__ import annotations

from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
from matplotlib import patheffects  # noqa: E402
from matplotlib.patches import Rectangle  # noqa: E402


def _ensure_parent(path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)


def bar_chart(path: Path, title: str, entries: list[tuple[str, float | None]]) -> None:
    _ensure_parent(path)
    labels = [label for label, _ in entries]
    values = [value for _, value in entries]
    numeric = [value for value in values if value is not None]
    minimum = min([0.0] + numeric) if numeric else -1.0
    maximum = max([0.0] + numeric) if numeric else 1.0
    if minimum == maximum:
        minimum -= 1.0
        maximum += 1.0
    span = maximum - minimum
    minimum -= span * 0.06
    maximum += span * 0.06

    figure, axis = plt.subplots(figsize=(6.2, 3.8), dpi=120)
    positions = np.arange(len(entries))
    for position, value in zip(positions, values):
        if value is None:
            axis.bar(position, maximum - minimum, bottom=minimum, color="#cccccc", width=0.55)
            axis.text(position, 0.0, "NA", ha="center", va="bottom", fontsize=10)
        else:
            axis.bar(position, value, bottom=0.0, color="#4a7bd0", width=0.55)
            axis.text(
                position,
                value + (span * 0.015 if value >= 0 else -span * 0.05),
                f"{value:.3f}",
                ha="center",
                va="bottom" if value >= 0 else "top",
                fontsize=9,
            )
    axis.axhline(0.0, color="#808080", linewidth=0.8)
    axis.set_xticks(positions)
    axis.set_xticklabels(labels)
    axis.set_ylim(minimum, maximum)
    axis.set_xlabel("algorithm")
    axis.set_ylabel("normalized W (dimensionless, 0-1)")
    axis.set_title(title)
    axis.spines["top"].set_visible(False)
    axis.spines["right"].set_visible(False)
    figure.tight_layout()
    figure.savefig(path)
    plt.close(figure)


def heatmap(
    path: Path,
    title: str,
    x_labels: list[str],
    y_labels: list[str],
    values: list[list[float | None]],
    minimum: float,
    maximum: float,
    x_label: str = "charging stations C",
    y_label: str = "graph nodes N",
    colorbar_label: str = "value",
    missing_labels: list[list[str]] | None = None,
    annotations: list[list[str | None]] | None = None,
) -> None:
    _ensure_parent(path)
    if maximum <= minimum:
        maximum = minimum + 1.0
    array = np.full((len(y_labels), len(x_labels)), np.nan, dtype=float)
    for row, row_values in enumerate(values):
        for column, value in enumerate(row_values):
            if value is not None:
                array[row, column] = value
    masked = np.ma.masked_invalid(array)
    colour_map = plt.get_cmap("Blues").copy()
    colour_map.set_bad("#cccccc")

    figure, axis = plt.subplots(figsize=(6.4, 4.6), dpi=120)
    image = axis.imshow(masked, cmap=colour_map, vmin=minimum, vmax=maximum, aspect="auto")
    axis.set_xticks(np.arange(len(x_labels)))
    axis.set_xticklabels(x_labels)
    axis.set_yticks(np.arange(len(y_labels)))
    axis.set_yticklabels(y_labels)
    axis.set_xlabel(x_label)
    axis.set_ylabel(y_label)
    axis.set_title(title)
    for row in range(len(y_labels)):
        for column in range(len(x_labels)):
            if np.isnan(array[row, column]):
                label = "NA"
                if missing_labels is not None:
                    label = missing_labels[row][column]
                if label == "TO":
                    axis.add_patch(
                        Rectangle(
                            (column - 0.5, row - 0.5),
                            1.0,
                            1.0,
                            facecolor="#e8a33d",
                            edgecolor="none",
                            zorder=2,
                        )
                    )
                axis.text(column, row, label, ha="center", va="center", fontsize=8, zorder=3)
            elif annotations is not None and annotations[row][column]:
                axis.text(
                    column,
                    row,
                    annotations[row][column],
                    ha="center",
                    va="center",
                    fontsize=7,
                    fontweight="bold",
                    color="white",
                    zorder=4,
                    path_effects=[patheffects.withStroke(linewidth=1.2, foreground="black")],
                )
    figure.colorbar(image, ax=axis, label=colorbar_label)
    figure.tight_layout()
    figure.savefig(path)
    plt.close(figure)

def score_chart(
    path: Path,
    title: str,
    algorithms: list[str],
    normalized: list[float | None],
    raw: list[float | None],
) -> None:
    """Grouped bars: normalized score (left axis) and origin score (right axis)."""
    _ensure_parent(path)
    positions = np.arange(len(algorithms))
    width = 0.36
    figure, axis = plt.subplots(figsize=(8.2, 4.4), dpi=120)
    axis_right = axis.twinx()

    normalized_bar = axis.bar(
        positions - width / 2,
        [value if value is not None else 0.0 for value in normalized],
        width,
        color="#4a7bd0",
        label="normalized score",
    )
    raw_bar = axis_right.bar(
        positions + width / 2,
        [value if value is not None else 0.0 for value in raw],
        width,
        color="#e8a33d",
        label="origin score",
    )

    for position, value in zip(positions, normalized):
        if value is None:
            axis.text(position - width / 2, 0.0, "NA", ha="center", va="bottom", fontsize=7)
        else:
            axis.text(
                position - width / 2,
                value,
                f"{value:.3f}",
                ha="center",
                va="bottom" if value >= 0 else "top",
                fontsize=7,
            )
    for position, value in zip(positions, raw):
        if value is None:
            axis_right.text(position + width / 2, 0.0, "NA", ha="center", va="bottom", fontsize=7)
        else:
            axis_right.text(
                position + width / 2,
                value,
                f"{value:.3f}",
                ha="center",
                va="bottom" if value >= 0 else "top",
                fontsize=7,
            )

    def limits(values: list[float | None]) -> tuple[float, float]:
        numbers = [value for value in values if value is not None]
        half = max([abs(value) for value in numbers] or [1.0]) * 1.08
        # Symmetric ranges put zero at 50% of the plot on both axes, so the two
        # zero lines coincide; each axis is scaled by its own maximum magnitude.
        return -half, half

    axis.set_ylim(*limits(normalized))
    axis_right.set_ylim(*limits(raw))
    axis.axhline(0.0, color="#808080", linewidth=0.8)
    axis_right.axhline(0.0, color="#808080", linewidth=0.8)

    axis.set_xticks(positions)
    axis.set_xticklabels(algorithms)
    axis.set_xlabel("")
    axis.set_ylabel("normalized score")
    axis_right.set_ylabel("origin score")
    axis.set_title(title, loc="center")
    axis.spines["top"].set_visible(False)
    axis_right.spines["top"].set_visible(False)

    handles = [normalized_bar, raw_bar]
    axis.legend(
        handles,
        [handle.get_label() for handle in handles],
        frameon=False,
        loc="upper center",
        bbox_to_anchor=(0.5, -0.16),
        ncol=2,
    )
    figure.tight_layout()
    figure.savefig(path, format="pdf")
    plt.close(figure)
