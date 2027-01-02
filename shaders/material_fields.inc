// Shared by the C uploader and HLSL. Keep color first for depth-only draws.
MATERIAL_VECTOR color,secondary,trim;
MATERIAL_VECTOR camera,layers,texST,maskST,properties,style;
MATERIAL_VECTOR channels,normalST,normal2ST,detailST,rampST,shadowTint,irisControl,skinAndView;
MATERIAL_VECTOR specular,steps,shade1,shade2,finish;
MATERIAL_VECTOR gradient,glintOffset,upperTint,lowerTint;
MATERIAL_VECTOR depthOrigin;
MATERIAL_VECTOR cap,capMasking,capTint,viewAxis,capST,capMaskST,capNormalST;
MATERIAL_VECTOR knitSkin,knitTint,knitLight,knitRim,knitScale,knitPattern;
MATERIAL_VECTOR layerFlags; // outer coverage, atlas UV, half, item emission mode
MATERIAL_VECTOR rampControl; // native ramp mode, shadow extent, scene depth, line mask
MATERIAL_VECTOR clothControl; // trim base (zero disables), trim source, specular alpha, height
MATERIAL_VECTOR clothLight; // suppress texture specular, generated dye, sheer hosiery, filter BC normal
MATERIAL_VECTOR clothShadow; // explicit shadow level on replacement shaders, alpha zero for scene lighting
MATERIAL_VECTOR capProjection,capShadow; // rotations, bump, ortho / shadow controls, UTS, culling
MATERIAL_VECTOR utsLight,utsRim,utsEdge,utsDirection; // color / power, inside mask, normal, feather / light mask, map reuse
MATERIAL_VECTOR firstST,secondST;
MATERIAL_VECTOR printInk[3],printST[3],printAngle;
