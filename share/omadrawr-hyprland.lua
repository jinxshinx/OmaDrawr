-- BEGIN OmaDrawr native blur
-- The Qt surface supplies its own translucent background. Keep Omarchy's
-- opacity controls from fading text and controls, and let Hyprland blur the
-- desktop behind this window with the active Omarchy glass settings.
o.window("^omadrawr$", {
  opacity = "1 1 override",
  no_dim = true,
  no_blur = false,
  xray = false,
})
-- END OmaDrawr native blur
