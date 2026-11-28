# Mimo Web Flasher (GitHub Pages)

This folder contains the complete 1-click Web Serial flasher for **Mimo** on the Seeed Studio XIAO ESP32-S3 (1.47" Display).

## How to Enable on GitHub Pages

1. Go to your repository on GitHub.
2. Click **Settings** > **Pages** (under Code and automation in the left sidebar).
3. Under **Build and deployment** > **Source**:
   - Branch: `main`
   - Folder: `/docs` (or root `/` if placing in a dedicated `gh-pages` branch)
4. Click **Save**.
5. After ~1 minute, GitHub will provide your live URL: `https://<your-username>.github.io/<your-repo>/`

## How Users Flash Mimo in 1 Click

1. Open the GitHub Pages link in **Google Chrome** or **Microsoft Edge** (Desktop).
2. Connect the Seeed Studio XIAO ESP32-S3 via a USB-C data cable.
3. Click **Connect & Install Mimo**.
4. Select the serial port in the browser popup.
5. The factory image (`mimo_factory_0x0000.bin`) will flash automatically to offset `0x0000` in ~30 seconds.
6. The device boots instantly into the Mimo avatar eyes!
