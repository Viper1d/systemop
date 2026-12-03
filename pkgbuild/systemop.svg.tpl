<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">
  <title>SystemOP</title>
  <desc>A system maintenance window seen from the front: a dark panel with window controls, an accent status pill, and a bold checkmark, each piece with a hard shadow.</desc>
  <defs>
    <linearGradient id="main" x1="0" y1="0" x2="1" y2="1">
      <stop stop-color="{{ icon_main }}"/>
      <stop offset="1" stop-color="{{ icon_main_end }}"/>
    </linearGradient>
  </defs>
  <g transform="translate(256 256) scale(1.2) translate(-256 -256)">
    <!-- The window; one hard shadow, matching Omarchy's Papercraft style. -->
    <rect x="76" y="92" width="360" height="328" rx="22" fill="{{ icon_shadow }}" transform="translate(0 8)"/>
    <rect x="76" y="92" width="360" height="328" rx="22" fill="{{ icon_body }}" stroke="{{ icon_edge }}" stroke-width="3"/>
    <!-- Window chrome: subtle status dots and accent pill. -->
    <circle cx="118" cy="134" r="10" fill="{{ icon_edge }}"/>
    <circle cx="150" cy="134" r="10" fill="{{ icon_edge }}" opacity=".7"/>
    <rect x="330" y="124" width="68" height="20" rx="10" fill="{{ icon_shadow }}" transform="translate(0 5)"/>
    <rect x="330" y="124" width="68" height="20" rx="10" fill="{{ icon_mark }}"/>
    <rect x="346" y="130" width="36" height="8" rx="4" fill="{{ icon_shadow }}" opacity=".3"/>
    <rect x="79" y="168" width="354" height="3" fill="{{ icon_edge }}" opacity=".55"/>
    <!-- The maintenance checkmark. -->
    <path d="M164 290L224 348L348 224" fill="none" stroke="{{ icon_shadow }}" stroke-width="40" stroke-linecap="round" stroke-linejoin="round" transform="translate(0 8)"/>
    <path d="M164 290L224 348L348 224" fill="none" stroke="url(#main)" stroke-width="40" stroke-linecap="round" stroke-linejoin="round"/>
  </g>
</svg>
