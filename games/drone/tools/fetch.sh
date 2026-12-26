#!/bin/bash
# usage: fetch.sh 545920 4185960 3000 <folder> : elevation and aerial images of a square, in UTM zone 10N meters
CX=$1; CY=$2; H=$3; mkdir -p "$4"; cd "$4"
E=https://elevation.nationalmap.gov/arcgis/rest/services/3DEPElevation/ImageServer/exportImage
N=https://imagery.nationalmap.gov/arcgis/rest/services/USGSNAIPPlus/ImageServer/exportImage
curl -s -m 100 -o height.tif "$E?bbox=$((CX-H)),$((CY-H)),$((CX+H)),$((CY+H))&bboxSR=26910&imageSR=26910&size=2049,2049&format=tiff&pixelType=F32&interpolation=RSP_BilinearInterpolation&f=image" &
for i in 0 1 2 3; do x=$((i%2)); y=$((i/2)); x0=$((CX-H+x*H)); y1=$((CY+H-y*H))
curl -s -m 100 -o img_$x$y.jpg "$N?bbox=$x0,$((y1-H)),$((x0+H)),$y1&bboxSR=26910&imageSR=26910&size=4000,4000&format=jpg&compressionQuality=92&f=image" & done; wait
gdal_translate -q -of ENVI height.tif height.raw
