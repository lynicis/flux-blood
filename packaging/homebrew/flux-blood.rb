class FluxBlood < Formula
  desc "Package manager and test runner for Flutter and Dart written in Blood"
  homepage "https://github.com/lynicis/flux-blood"
  version "@VERSION@"
  license "MIT"

  on_macos do
    depends_on arch: :arm64
    url "https://github.com/lynicis/flux-blood/releases/download/v#{version}/flux-v#{version}-macos-arm64.tar.gz"
    sha256 "@MACOS_ARM@"
  end

  on_linux do
    if Hardware::CPU.arm?
      url "https://github.com/lynicis/flux-blood/releases/download/v#{version}/flux-v#{version}-linux-arm64.tar.gz"
      sha256 "@LINUX_ARM@"
    else
      url "https://github.com/lynicis/flux-blood/releases/download/v#{version}/flux-v#{version}-linux-x86_64.tar.gz"
      sha256 "@LINUX_X64@"
    end
    depends_on "curl"
  end

  conflicts_with "flux-cli", "flux", because: "all install a flux executable"

  def install
    bin.install "flux"
  end

  test do
    assert_equal "flux #{version}", shell_output("#{bin}/flux --version").strip
  end
end
