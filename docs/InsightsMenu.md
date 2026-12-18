# Insights Menu

## Overview

The Insights Menu is a PySide6 window that launches automatically when the race replay starts. It provides quick access to telemetry analysis tools and insight windows. The menu stays open alongside the replay and allows you to launch multiple insight windows.

![Insights Menu](../resources/insights-menu.png)

### Active Insights
- **Example Insight Window** - A working example demonstrating the PitWallWindow pattern
- **Telemetry Stream Viewer** - View raw telemetry data in real-time
- **Race Position Chart** - Compare drivers' positions at the end of each completed lap.
- **Overtake Counter** - Count on-track passes per driver, and see who passed whom on which lap.

### Race Position Chart

Open **Race Analysis > Race Position Chart** at any point in a race replay, even
when paused. Lap 0 shows the grid. A first observed position can stand in for
a missing grid slot, but does not count towards grid-based gains. Each trace
advances on that driver's lap completion. A hollow endpoint marks the last
recorded position once a retirement is visible.

Click legend entries to compare drivers. Up to four selections show a comparison
HUD. Tyre markers show compound, and crosses show pit visits, including passages
without tyre changes. Shaded bands mark completed SC, VSC and red-flag laps.

**Summary** opens a live sortable table. Positive deltas indicate positions gained.
Best and worst exclude the grid. Click outside the table or press Esc to close it.

**Analysis** counts completed laps in P1 and averages recorded lap-end positions.
Max gain and loss compare consecutive crossings, including lap 1 against an
official grid slot. Stint +/- compares the first and latest recorded crossings
of the latest FastF1 stint, not the pit entry. Last pit +/- compares the lap
before a pit visit with the following lap, using the latest complete pair.
Hover over the changes for lap references and earlier stints or visits.
Positive means places gained. These changes include all race events, not just
overtakes or time lost in the pits. Missing comparisons display a dash.

Scroll or pinch to zoom, drag to pan, and use Undo, Redo or Reset to change views.
Press I for the legend, Shift+I for the HUD or H for help.

### Overtake Counter

Open **Race Analysis > Overtake Counter** during a race replay. It compares the
same lap-end positions as the Race Position Chart: a driver passes another on
lap N when they were behind at the end of lap N - 1 and ahead at the end of
lap N. A pass shows once both drivers have crossed the line, and rewinding
takes it away again.

Places that change hands through the pits, a retirement or a lap under a safety
car, VSC or red flag are not counted: a swap is skipped when either driver was
on an in-lap, out-lap or their last lap, or when the lap ran under one of those
flags. Flag periods are in leader laps, so lapped drivers are matched by lap
number. Because positions are only known at the line, two swaps between the
same drivers within one lap cancel out.

The table shows passes made and suffered, the net, and **Start**: places gained
from the official grid slot to the end of lap 1 (a dash without a grid slot).
Click a driver to list only their passes.

## Usage

The menu launches automatically when you start a race replay and open a "Race" session.

## Adding New Buttons to the Menu

To add a new insight button to the menu, follow these steps:

### Step 1: Create Your Insight Window

First, create your insight window using the `PitWallWindow` base class:

```python
# src/insights/my_custom_insight.py
from src.gui.pit_wall_window import PitWallWindow
from PySide6.QtWidgets import QWidget, QVBoxLayout, QLabel

class MyCustomInsight(PitWallWindow):
    """My custom telemetry insight."""
    
    def setup_ui(self):
        """Create the custom UI."""
        central_widget = QWidget()
        self.setCentralWidget(central_widget)
        
        layout = QVBoxLayout(central_widget)
        self.data_label = QLabel("Waiting for data...")
        layout.addWidget(self.data_label)
    
    def on_telemetry_data(self, data):
        """Process incoming telemetry data."""
        # Your data processing logic
        self.data_label.setText(f"Latest data: {data}")
    
    def on_stream_error(self, error_msg):
        """Handle errors."""
        self.data_label.setText(f"Error: {error_msg}")
```

### Step 2: Add a Launch Method

In `src/gui/insights_menu.py`, add a launch method for your insight:

```python
def launch_my_custom_insight(self):
    """Launch my custom insight window."""
    print("🚀 Launching: My Custom Insight")
    from src.insights.my_custom_insight import MyCustomInsight
    window = MyCustomInsight()
    window.show()
    self.opened_windows.append(window)
```

### Step 3: Add the Button to a Category

In the `setup_ui()` method of `InsightsMenu`, add your button to an existing category or create a new one:

**Adding to an existing category:**

```python
content_layout.addWidget(self.create_category_section(
    "Live Telemetry",
    [
        ("Telemetry Stream Viewer", "View raw telemetry data", self.launch_telemetry_viewer),
        ("My Custom Insight", "Description of what it does", self.launch_my_custom_insight),  # Add here
    ]
))
```

**Creating a new category:**

```python
content_layout.addWidget(self.create_category_section(
    "Custom Analysis",
    [
        ("My Custom Insight", "Description of what it does", self.launch_my_custom_insight),
    ]
))
```

### Step 4: Test Your Button

Run the menu standalone to test your new button:

```bash
python -m src.gui.insights_menu
```

This will open the Insights Menu without starting a replay. The window wouldn't be connected to telemetry unless you start a replay, but you can verify that the button launches your insight window correctly.s

## Architecture

### Menu Structure
```
InsightsMenu (QMainWindow)
├── Header
│   ├── Title: "🏎️ F1 Insights"
│   └── Subtitle: "Launch telemetry insights and analysis tools"
├── Scrollable Content (QScrollArea)
│   ├── Category Section 1
│   │   ├── Category Label (e.g., "EXAMPLE INSIGHTS")
│   │   ├── Separator Line
│   │   ├── Insight Button 1 (name + description)
│   │   ├── Insight Button 2
│   │   └── ...
│   ├── Category Section 2
│   │   └── ...
│   └── Stretch (pushes footer to bottom)
└── Footer
    ├── Info Label: "Requires telemetry stream enabled"
    └── Close Menu Button
```

### Key Components

**`create_category_section(category_name, insights)`**
- Creates a category section with multiple insight buttons
- `insights`: List of tuples `(name, description, callback)`
- Each tuple becomes a clickable button

**`create_insight_button(name, description, callback)`**
- Creates a styled button with bold name and smaller description
- Minimum height: 50px
- Connects the button to the launch callback

**`opened_windows` list**
- Keeps references to all launched insight windows
- Prevents Python from garbage collecting active windows
- Windows remain open even if menu is closed

### Launch Process

1. User starts replay with `python main.py --viewer`
2. `main.py` calls `launch_insights_menu()` from `src.run_session`
3. Menu window is created and shown
4. User clicks insight buttons to open analysis windows
5. Each insight launches in its own window with independent telemetry connection

## Customization

### Styling

The menu uses inline stylesheets (no external CSS). The default theme is dark with minimal styling:

- **Background**: Dark (inherits from system theme)
- **Font**: Arial at various sizes (24pt title, 12pt buttons, 10pt descriptions)
- **Buttons**: Minimum 50px height with name and description
- **Cursor**: Pointing hand cursor on buttons

To customize the appearance, edit the `setup_ui()` method and add a stylesheet:

```python
self.setStyleSheet("""
    QMainWindow {
        background-color: #1e1e1e;
    }
    QPushButton {
        background-color: #2d2d2d;
        border: 1px solid #3d3d3d;
        border-radius: 4px;
        padding: 8px;
    }
    QPushButton:hover {
        border: 1px solid #e10600;  /* Ferrari red */
        background-color: #3d3d3d;
    }
""")
```

### Window Size and Position

Adjust in `__init__()`:

```python
self.setGeometry(50, 50, 300, 600)  # x, y, width, height
```

### Button Layout and Appearance

Modify `create_insight_button()` to customize buttons:

```python
def create_insight_button(self, name, description, callback):
    button = QPushButton()
    
    # Custom layout
    btn_layout = QVBoxLayout()
    name_label = QLabel(name)
    name_label.setFont(QFont("Arial", 14, QFont.Bold))  # Larger font
    
    desc_label = QLabel(description)
    desc_label.setFont(QFont("Arial", 9, QFont.Italic))  # Italic description
    
    btn_layout.addWidget(name_label)
    btn_layout.addWidget(desc_label)
    
    button.setLayout(btn_layout)
    button.setMinimumHeight(60)  # Taller buttons
    button.clicked.connect(callback)
    
    return button
```

## See Also

- [PitWallWindow.md](./PitWallWindow.md) - Base class for creating insights
- [../src/gui/insights_menu.py](../src/gui/insights_menu.py) - Menu implementation
- [../src/insights/example_pit_wall_window.py](../src/insights/example_pit_wall_window.py) - Example insight
