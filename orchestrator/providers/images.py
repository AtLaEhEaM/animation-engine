"""Picture models, for artwork. None is chosen yet (SPEC.md section 18), and videos do not need one."""
from . import ProviderError


class ImageProvider:
    name = "none"

    def generate(self, prompt, size):
        """The bytes of a PNG."""
        raise ProviderError("No image model is set up. The characters and the studio are drawn by the engine, so videos do not need one.", permanent=True)
