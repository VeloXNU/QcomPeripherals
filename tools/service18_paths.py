"""Shared locations for iOS 18 service inputs and signed artifacts."""
from pathlib import Path


def service_paths(root: Path, options):
    if options.load_test:
        source, variant = "service18-load", "load-test"
    elif options.standard_hci:
        source, variant = "service18-hci", "standard-hci"
    elif options.qca_bootstrap:
        source, variant = "service18-bt", "qca-bootstrap"
    else:
        source, variant = "service18", ""
    if options.service_dir:
        tree = options.service_dir.resolve()
        return tree, tree / "packed" / (variant or "wifi")
    return root / "out" / source, root / "out/22G100" / variant
