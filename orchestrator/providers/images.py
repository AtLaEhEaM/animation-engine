"""Picture models, for artwork. None is set up at first (SPEC.md section 18), and videos do not need one."""
import base64, binascii

from . import ProviderError

SIZES = ("1024x1024", "1536x1024", "1024x1536")


class ImageProvider:
    name = "none"

    def generate(self, prompt, size, transparent=False):
        """The bytes of a PNG."""
        raise ProviderError("No image model is set up. Name one under Settings. The characters and the studio are drawn by the engine, so videos do not need one.", permanent=True)


class OpenAiCompatible(ImageProvider):
    """A service with OpenAI's route /images/generations. That is OpenAI itself, or a program on this computer such as LocalAI."""

    def __init__(self, endpoint, model, key=None, transport=None):
        import httpx
        self.endpoint, self.name = endpoint.rstrip("/"), model
        self.http = httpx.Client(timeout=300, transport=transport, headers={"Authorization": f"Bearer {key}"} if key else {})

    def generate(self, prompt, size, transparent=False):
        import httpx
        body = {"model": self.name, "prompt": prompt, "size": size, "n": 1}
        if self.name.startswith("gpt-image"):  # These always send the picture itself, and refuse to be asked for it.
            body.update(output_format="png", **({"background": "transparent"} if transparent else {}))
        else:
            body["response_format"] = "b64_json"
        try:
            answer = self.http.post(self.endpoint + "/images/generations", json=body)
        except httpx.TimeoutException:
            raise ProviderError("The image model did not answer in time.") from None
        except httpx.HTTPError as error:
            raise ProviderError(f"The image model cannot be reached at {self.endpoint}: {error}") from None
        if answer.status_code != 200:
            raise ProviderError(f"The image model refused the request ({answer.status_code}): {answer.text[:300]}")
        try:
            return base64.b64decode(answer.json()["data"][0]["b64_json"], validate=True)
        except (ValueError, KeyError, IndexError, TypeError, binascii.Error):
            raise ProviderError("The image model's answer holds no picture.") from None


def make(settings):
    """The provider that the config's image_generation asks for."""
    if settings.get("provider", "none") == "none":
        return ImageProvider()
    from ..config import secret
    missing = [name for name in ("endpoint", "model") if not settings.get(name)]
    if missing:
        raise ProviderError(f"image_generation needs {' and '.join(missing)} too.", permanent=True)
    try:
        key = secret(settings.get("secret_ref"))
    except RuntimeError as error:
        raise ProviderError(str(error), permanent=True) from None
    return OpenAiCompatible(settings["endpoint"], settings["model"], key)
