"""Validated loader for the shared QGC Docker variant manifest, and the builder image push target."""

from __future__ import annotations

from typing import TYPE_CHECKING, TypedDict, cast

from common.io import read_json
from common.paths import REPO_ROOT

if TYPE_CHECKING:
    from pathlib import Path

VARIANTS_JSON = REPO_ROOT / "deploy/docker/variants.json"


class DockerVariant(TypedDict):
    id: str
    ci_variant: str
    platform: str
    selector: str
    target: str
    image: str
    artifact_pattern: str
    package_pattern: str
    build_args: dict[str, str]


_STRING_FIELDS = (
    "id",
    "ci_variant",
    "platform",
    "selector",
    "target",
    "image",
    "artifact_pattern",
    "package_pattern",
)
_REQUIRED_FIELDS = {*_STRING_FIELDS, "build_args"}
_SELECTORS = {"linux", "android"}


def load_variants(path: Path = VARIANTS_JSON) -> list[DockerVariant]:
    """Load Docker variants and reject malformed or ambiguous definitions."""
    payload = read_json(path)
    if not isinstance(payload, dict) or not isinstance(payload.get("variants"), list):
        raise ValueError(f"{path} must contain a top-level 'variants' list")

    variants: list[DockerVariant] = []
    seen_ids: set[str] = set()
    seen_ci_variants: set[str] = set()
    for index, value in enumerate(payload["variants"]):
        context = f"{path}: variant {index}"
        if not isinstance(value, dict):
            raise ValueError(f"{context} must be an object")
        missing = sorted(_REQUIRED_FIELDS - value.keys())
        if missing:
            raise ValueError(f"{context} is missing required fields: {', '.join(missing)}")
        for field in _STRING_FIELDS:
            if not isinstance(value[field], str):
                raise ValueError(f"{context}.{field} must be a string")
            if not field.endswith("_pattern") and not value[field].strip():
                raise ValueError(f"{context}.{field} must not be empty")
        if not (value["artifact_pattern"] or value["package_pattern"]):
            raise ValueError(f"{context} must have an artifact_pattern or a package_pattern")
        build_args = value["build_args"]
        if not isinstance(build_args, dict) or not all(
            isinstance(key, str) and isinstance(item, str) for key, item in build_args.items()
        ):
            raise ValueError(f"{context}.build_args must map strings to strings")
        if value["selector"] not in _SELECTORS:
            raise ValueError(f"{context}.selector must be one of: {', '.join(sorted(_SELECTORS))}")
        variant_id = value["id"]
        if variant_id in seen_ids:
            raise ValueError(f"{context}.id duplicates {variant_id!r}")
        seen_ids.add(variant_id)
        ci_variant = value["ci_variant"]
        if ci_variant in seen_ci_variants:
            raise ValueError(f"{context}.ci_variant duplicates {ci_variant!r}")
        seen_ci_variants.add(ci_variant)
        variants.append(cast("DockerVariant", value))
    return variants


def resolve_push_target(event_name: str, repo: str, ref: str) -> str:
    """Registry to push the builder image to, or '' for no push.

    Pushes happen only from the upstream repo on a push event: GHCR for
    master/Stable branches, Docker Hub (dronecode/qgroundcontrol) for v* release
    tags. Forks, PRs, and any other repo always resolve to '' (no push).
    """
    if event_name != "push" or repo != "mavlink/qgroundcontrol":
        return ""
    if ref == "refs/heads/master" or ref.startswith("refs/heads/Stable"):
        return "ghcr.io/mavlink/qgroundcontrol"
    if ref.startswith("refs/tags/v"):
        return "dronecode/qgroundcontrol"
    return ""
