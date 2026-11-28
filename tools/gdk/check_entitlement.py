"""Authorize the isolated MW3 smoke job before starting the game."""
import json
import os
import sys
import urllib.error
import urllib.parse
import urllib.request

ENDPOINT = "https://id-check.hokroute.workers.dev/entitlement"
PRODUCT = "9MWLCKRNH7LC"


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, request, fp, code, message, headers, url):
        return None


def request_json(url, token):
    opener = urllib.request.build_opener(NoRedirect())
    request = urllib.request.Request(url, headers={
        "Authorization": f"Bearer {token}",
        "Accept": "application/json",
        "User-Agent": "MW3-Startup-Smoke/1.0 (+https://github.com/lizardpeter/modern-warfare-3-decomp)",
    })
    with opener.open(request, timeout=15) as response:
        return json.loads(response.read(16384))


def main():
    try:
        request_url = os.environ["ACTIONS_ID_TOKEN_REQUEST_URL"]
        separator = "&" if "?" in request_url else "?"
        audience = urllib.parse.urlencode({"audience": ENDPOINT})
        token = request_json(request_url + separator + audience, os.environ["ACTIONS_ID_TOKEN_REQUEST_TOKEN"])["value"]
    except (OSError, ValueError, KeyError, TypeError):
        sys.exit("GitHub Actions could not issue a workload identity for the entitlement check")
    try:
        decision = request_json(f"{ENDPOINT}?product={PRODUCT}", token)
    except urllib.error.HTTPError as error:
        sys.exit(f"MW3 entitlement check failed (HTTP {error.code})")
    except (OSError, ValueError, KeyError, TypeError):
        sys.exit("MW3 entitlement check could not be completed")

    if decision != {"approved": True, "product": PRODUCT} or decision["approved"] is not True:
        sys.exit("MW3 entitlement approval missing")
    print(f"Worker approved the MW3 PC smoke launch ({PRODUCT})")


if __name__ == "__main__":
    main()
