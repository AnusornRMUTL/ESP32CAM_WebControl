const char INDEX_HTML[] = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <title>ESP32-CAM WEB SERVER</title>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <style>
    body { font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; background-color: #121212; color: #fff; text-align: center; margin: 0; padding: 0; }
    h1 { background-color: #1a1a1a; padding: 20px; margin: 0; color: #4CAF50; border-bottom: 2px solid #333; }
    .container { display: flex; flex-direction: column; align-items: center; padding: 20px; }
    #stream { width: 100%; max-width: 640px; border: 4px solid #333; border-radius: 8px; margin-bottom: 20px; box-shadow: 0 4px 8px rgba(0,0,0,0.5); }
    .controls { display: grid; grid-template-columns: repeat(auto-fit, minmax(200px, 1fr)); gap: 15px; width: 100%; max-width: 640px; background: #1e1e1e; padding: 20px; border-radius: 8px; box-shadow: 0 4px 8px rgba(0,0,0,0.5); }
    .control-group { display: flex; flex-direction: column; align-items: flex-start; }
    label { font-size: 14px; margin-bottom: 8px; color: #ccc; }
    input[type=range] { width: 100%; -webkit-appearance: none; background: #333; height: 6px; border-radius: 3px; outline: none; }
    input[type=range]::-webkit-slider-thumb { -webkit-appearance: none; appearance: none; width: 15px; height: 15px; border-radius: 50%; background: #4CAF50; cursor: pointer; }
    select { width: 100%; padding: 8px; border-radius: 4px; border: 1px solid #444; background: #222; color: #fff; font-size: 14px; }
    button { background-color: #4CAF50; border: none; color: white; padding: 10px 20px; text-align: center; display: inline-block; font-size: 16px; margin-top: 10px; cursor: pointer; border-radius: 5px; transition: background 0.3s; }
    button:hover { background-color: #45a049; }
    .toggle { display: flex; align-items: center; width: 100%; justify-content: space-between; }
    .switch { position: relative; display: inline-block; width: 40px; height: 20px; }
    .switch input { opacity: 0; width: 0; height: 0; }
    .slider { position: absolute; cursor: pointer; top: 0; left: 0; right: 0; bottom: 0; background-color: #ccc; transition: .4s; border-radius: 20px; }
    .slider:before { position: absolute; content: ""; height: 16px; width: 16px; left: 2px; bottom: 2px; background-color: white; transition: .4s; border-radius: 50%; }
    input:checked + .slider { background-color: #4CAF50; }
    input:checked + .slider:before { transform: translateX(20px); }
  </style>
</head>
<body>
  <h1>ESP32-CAM Dashboard</h1>
  <div class="container">
    <img id="stream" src="" crossorigin>
    <div class="controls">
      <div class="control-group">
        <label for="framesize">Resolution</label>
        <select id="framesize" onchange="updateConfig(this)">
            <option value="10">UXGA (1600x1200)</option>
            <option value="9">SXGA (1280x1024)</option>
            <option value="8">XGA (1024x768)</option>
            <option value="7">SVGA (800x600)</option>
            <option value="6" selected>VGA (640x480)</option>
            <option value="5">CIF (400x296)</option>
            <option value="4">QVGA (320x240)</option>
        </select>
      </div>
      <div class="control-group">
        <label for="quality">Quality (Lower is Better)</label>
        <input type="range" id="quality" min="10" max="63" value="10" onchange="updateConfig(this)">
      </div>
      <div class="control-group">
        <label for="brightness">Brightness</label>
        <input type="range" id="brightness" min="-2" max="2" value="0" onchange="updateConfig(this)">
      </div>
      <div class="control-group">
        <label for="contrast">Contrast</label>
        <input type="range" id="contrast" min="-2" max="2" value="0" onchange="updateConfig(this)">
      </div>
      <div class="control-group">
        <label for="saturation">Saturation</label>
        <input type="range" id="saturation" min="-2" max="2" value="0" onchange="updateConfig(this)">
      </div>
      <div class="control-group">
        <label for="special_effect">Special Effect</label>
        <select id="special_effect" onchange="updateConfig(this)">
            <option value="0" selected>No Effect</option>
            <option value="1">Negative</option>
            <option value="2">Grayscale</option>
            <option value="3">Red Tint</option>
            <option value="4">Green Tint</option>
            <option value="5">Blue Tint</option>
            <option value="6">Sepia</option>
        </select>
      </div>
      <div class="control-group toggle">
        <label for="hmirror">H-Mirror</label>
        <label class="switch"><input type="checkbox" id="hmirror" checked onchange="updateConfig(this)"><span class="slider"></span></label>
      </div>
      <div class="control-group toggle">
        <label for="vflip">V-Flip</label>
        <label class="switch"><input type="checkbox" id="vflip" checked onchange="updateConfig(this)"><span class="slider"></span></label>
      </div>
      <div class="control-group toggle">
        <label for="awb">AWB (Auto White Balance)</label>
        <label class="switch"><input type="checkbox" id="awb" checked onchange="updateConfig(this)"><span class="slider"></span></label>
      </div>
      <div class="control-group">
        <label for="rotation">Rotation</label>
        <select id="rotation" onchange="rotateImage(this)">
            <option value="0" selected>0&deg;</option>
            <option value="90">90&deg; (Right)</option>
            <option value="180">180&deg;</option>
            <option value="270">270&deg; (Left)</option>
        </select>
      </div>
      <div class="control-group">
        <button id="save_btn" onclick="saveImage()" style="width:100%; margin-top: 25px;">Save Picture 📸</button>
      </div>
    </div>
  </div>
  <script>
    document.addEventListener("DOMContentLoaded", function() {
      var streamUrl = window.location.protocol + "//" + window.location.hostname + ":81/stream";
      document.getElementById("stream").src = streamUrl;
    });

    function updateConfig(el) {
        var value;
        if(el.type === 'checkbox') {
            value = el.checked ? 1 : 0;
        } else {
            value = el.value;
        }
        var url = '/control?var=' + el.id + '&val=' + value;
        fetch(url).then(response => {
            console.log("Config updated: " + el.id + "=" + value);
        }).catch(err => {
            console.error("Fetch error:", err);
        });
    }

    let currentRotation = 0;
    
    function rotateImage(el) {
        currentRotation = parseInt(el.value);
        var img = document.getElementById('stream');
        img.style.transform = `rotate(${currentRotation}deg)`;
        console.log("Image rotated to " + currentRotation + " degrees");
    }

    function saveImage() {
        var img = document.getElementById('stream');
        var canvas = document.createElement('canvas');
        var ctx = canvas.getContext('2d');
        
        // Handle canvas dimensions based on rotation
        if (currentRotation === 90 || currentRotation === 270) {
            canvas.width = img.naturalHeight;
            canvas.height = img.naturalWidth;
        } else {
            canvas.width = img.naturalWidth;
            canvas.height = img.naturalHeight;
        }
        
        // Move origin to center to rotate around center
        ctx.translate(canvas.width / 2, canvas.height / 2);
        ctx.rotate(currentRotation * Math.PI / 180);
        
        // Draw image offset by half its width and height (since origin is center)
        ctx.drawImage(img, -img.naturalWidth / 2, -img.naturalHeight / 2);
        
        // Convert to Blob and download
        canvas.toBlob(function(blob) {
            if(!blob) {
               console.error("Canvas to blob conversion failed. Check CORS limits.");
               alert("Unable to save. Cross-Origin block from stream.");
               return;
            }
            var url = URL.createObjectURL(blob);
            var a = document.createElement('a');
            a.href = url;
            a.download = `esp32cam_${new Date().getTime()}.jpg`;
            document.body.appendChild(a);
            a.click();
            document.body.removeChild(a);
            URL.revokeObjectURL(url);
        }, 'image/jpeg', 1.0);
    }
  </script>
</body>
</html>
)rawliteral";
