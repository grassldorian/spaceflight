#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ShaderCore.h"

class FPlanetSimShadersModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// Materials (Custom node include paths) and global shaders can then use
		// "/PlanetSim/Public/<file>.ush". Cooked builds don't ship shader sources,
		// so only map the folder when it exists.
		const FString ShaderDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders")));
		if (FPaths::DirectoryExists(ShaderDir))
		{
			AddShaderSourceDirectoryMapping(TEXT("/PlanetSim"), ShaderDir);
		}
	}
};

IMPLEMENT_MODULE(FPlanetSimShadersModule, PlanetSimShaders)
