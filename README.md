# NimitNet NOC

Responsive static dashboard for the NimitNet network project.

## Publish
1. In repository Settings → Pages, choose **GitHub Actions** as the source.
2. Push to main; the workflow deploys the site.
3. Expected URL: https://haymayia.github.io/wifiesp32/

## Important data note
The dashboard currently uses illustrative sample data. GitHub Pages is static hosting and cannot directly access a private router's LAN. Live metrics require a supported, secured router-side API or monitoring service. Do not expose router admin credentials or an unauthenticated management API publicly.

## Features
- Responsive network operations dashboard
- Dark/light mode
- Accent colour presets and compact density
- Client list search
- Network topology view
- Bandwidth chart and diagnostics interface
- Custom SVG favicon
