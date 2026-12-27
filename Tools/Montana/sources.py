"""Versioned USGS downloads. No editor dependency."""
from pathlib import Path
import hashlib
import json
import requests
from requests.adapters import HTTPAdapter
from urllib3.util.retry import Retry

NHD = "https://hydro.nationalmap.gov/arcgis/rest/services/nhd/MapServer"
TNM = "https://tnmaccess.nationalmap.gov/api/v1/products"


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def session():
    s = requests.Session()
    retry = Retry(total=3, backoff_factor=1, status_forcelist=(429, 500, 502, 503, 504))
    s.mount("https://", HTTPAdapter(max_retries=retry))
    return s


def discover(cfg):
    """List candidates only. Never silently replace a pinned survey."""
    from pyproj import Transformer
    t = Transformer.from_crs(cfg["epsg"], 4326, always_xy=True)
    bbox = t.transform_bounds(*cfg["nhd_extent_m"])
    with session() as s:
        offset = 0
        while True:
            r = s.get(TNM, params={"bbox": ",".join(map(str, bbox)), "max": 100,
                      "datasets": "Digital Elevation Model (DEM) 1 meter",
                      "outputFormat": "JSON", "offset": offset}, timeout=(15, 100))
            r.raise_for_status()
            page = r.json()
            for item in page["items"]:
                print(item["title"], item["publicationDate"], item["sourceId"], item["downloadURL"])
            offset += len(page["items"])
            if not page["items"] or offset >= page["total"]:
                return


def fetch(s, url, path, digest, offline, params=None):
    if not path.exists():
        if offline:
            raise FileNotFoundError(path)
        tmp = path.with_suffix(".part")
        with s.get(url, params=params, stream=True, timeout=(20, 180)) as r:
            r.raise_for_status()
            with tmp.open("wb") as f:
                for chunk in r.iter_content(1024 * 1024):
                    f.write(chunk)
        if sha(tmp) != digest:
            raise ValueError(f"New or incomplete survey {tmp}, inspect before changing hash: {sha(tmp)}")
        tmp.replace(path)
    elif sha(path) != digest:
        raise ValueError(f"Input checksum mismatch: {path}")
    return path


def acquire(cfg, cache, offline):
    cache.mkdir(parents=True, exist_ok=True)
    dems, vectors = [], {}
    with session() as s:
        for dem in cfg["dem"]:
            url = dem["url"]
            if not url.startswith("https://prd-tnm.s3.amazonaws.com/StagedProducts/Elevation/"):
                raise ValueError("Expected a USGS elevation product")
            dems.append(fetch(s, url, cache / Path(url).name, dem["sha256"], offline))
        for layer in ("6", "9", "12"):
            params = dict(geometry=",".join(map(str, cfg["nhd_extent_m"])), inSR=cfg["epsg"],
                          geometryType="esriGeometryEnvelope", spatialRel="esriSpatialRelIntersects",
                          outSR=4326, where="1=1", outFields="*", f="geojson")
            path = cache / f"nhd_{layer}_{cfg['nhd_sha256'][layer][:12]}.geojson"
            fetch(s, f"{NHD}/{layer}/query", path, cfg["nhd_sha256"][layer], offline, params)
            data = json.loads(path.read_bytes())
            if data.get("exceededTransferLimit") or data.get("properties", {}).get("exceededTransferLimit"):
                raise ValueError("NHD truncated: subdivide the source query")
            if data["features"]:
                vectors[layer] = path
    return dems, vectors
