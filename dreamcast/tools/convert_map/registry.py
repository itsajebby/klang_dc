"""Plug-ins: one per tag group, each writing one section of the container.

A plug-in is a module in convert_map/plugins/ that defines a subclass of
Plugin decorated with @register. Every module there is imported when the
converter starts (discover), and so registers itself; the sections are
written in the plug-ins' order.
"""

import importlib
import pkgutil
from dataclasses import dataclass, field

PLUGINS = {}


@dataclass
class Result:
    """what a plug-in made: its section's payload, and what it reports"""
    payload: bytes
    count: int = 0
    flags: int = 0
    report: dict = field(default_factory=dict)
    summary: str = ""


class Plugin:
    name = ""            # on the command line (--only, --skip)
    section_id = b""     # four characters
    version = 1          # of the section's own layout
    order = 100          # sections are written in this order
    default = True       # runs unless --only leaves it out; False: only when named (--only or --with)

    @classmethod
    def add_arguments(cls, parser) -> None:
        """the plug-in's own command-line options"""

    def convert(self, xmap, options) -> Result:
        raise NotImplementedError


def register(plugin: type) -> type:
    if plugin.name in PLUGINS or len(plugin.section_id) != 4:
        raise ValueError(f"plug-in {plugin.name!r}: a duplicate, or its section id is not four characters")
    PLUGINS[plugin.name] = plugin
    return plugin


def discover() -> list:
    from . import plugins
    for module in pkgutil.iter_modules(plugins.__path__):
        importlib.import_module(f"{plugins.__name__}.{module.name}")
    return sorted(PLUGINS.values(), key=lambda plugin: (plugin.order, plugin.name))
