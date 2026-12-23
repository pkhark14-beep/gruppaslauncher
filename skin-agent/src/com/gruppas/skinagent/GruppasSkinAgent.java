package com.gruppas.skinagent;

import com.gruppas.skinagent.asm.ClassReader;
import com.gruppas.skinagent.asm.ClassVisitor;
import com.gruppas.skinagent.asm.ClassWriter;
import com.gruppas.skinagent.asm.MethodVisitor;
import com.gruppas.skinagent.asm.Opcodes;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.lang.instrument.ClassFileTransformer;
import java.lang.instrument.Instrumentation;
import java.security.ProtectionDomain;
import java.util.jar.JarFile;

public final class GruppasSkinAgent {

    private GruppasSkinAgent() {}

    public static void premain(String agentArgs, Instrumentation inst) {
        try {
            File selfJar = new File(GruppasSkinAgent.class.getProtectionDomain().getCodeSource().getLocation().toURI());
            File bootJar = new File(selfJar.getParentFile(), "gruppas-skin-boot-1.0.jar");
            try (InputStream is = GruppasSkinAgent.class.getResourceAsStream("/boot-runtime.jar")) {
                if (is != null) {
                    ByteArrayOutputStream baos = new ByteArrayOutputStream();
                    byte[] buf = new byte[4096];
                    int n;
                    while ((n = is.read(buf)) != -1) {
                        baos.write(buf, 0, n);
                    }
                    byte[] data = baos.toByteArray();
                    if (!bootJar.exists() || bootJar.length() != data.length) {
                        try (FileOutputStream fos = new FileOutputStream(bootJar)) {
                            fos.write(data);
                        }
                    }
                    inst.appendToBootstrapClassLoaderSearch(new JarFile(bootJar));
                }
            }
        } catch (Throwable t) {
            System.err.println("[GruppasSkinAgent] Failed to append bootstrap runtime: " + t.getMessage());
        }

        inst.addTransformer(new ClassFileTransformer() {
            @Override
            public byte[] transform(ClassLoader loader,
                                    String className,
                                    Class<?> classBeingRedefined,
                                    ProtectionDomain protectionDomain,
                                    byte[] classfileBuffer) {
                if (!"com/mojang/authlib/yggdrasil/YggdrasilMinecraftSessionService".equals(className)) {
                    return null;
                }
                try {
                    ClassReader cr = new ClassReader(classfileBuffer);
                    ClassWriter cw = new ClassWriter(cr, ClassWriter.COMPUTE_MAXS);
                    ClassVisitor cv = new ClassVisitor(Opcodes.ASM9, cw) {
                        @Override
                        public MethodVisitor visitMethod(int access, String name, String descriptor, String signature, String[] exceptions) {
                            MethodVisitor mv = super.visitMethod(access, name, descriptor, signature, exceptions);
                            if ("getPackedTextures".equals(name)
                                    && "(Lcom/mojang/authlib/GameProfile;)Lcom/mojang/authlib/properties/Property;".equals(descriptor)) {
                                return new MethodVisitor(Opcodes.ASM9, mv) {
                                    @Override
                                    public void visitInsn(int opcode) {
                                        if (opcode == Opcodes.ARETURN) {
                                            super.visitVarInsn(Opcodes.ALOAD, 1);
                                            super.visitInsn(Opcodes.SWAP);
                                            super.visitMethodInsn(
                                                    Opcodes.INVOKESTATIC,
                                                    "com/gruppas/skinagent/GruppasSkinRuntime",
                                                    "resolvePacked",
                                                    "(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;",
                                                    false
                                            );
                                            super.visitTypeInsn(Opcodes.CHECKCAST, "com/mojang/authlib/properties/Property");
                                        }
                                        super.visitInsn(opcode);
                                    }
                                };
                            }
                            if ("getTextures".equals(name)
                                    && "(Lcom/mojang/authlib/GameProfile;Z)Ljava/util/Map;".equals(descriptor)) {
                                return new MethodVisitor(Opcodes.ASM9, mv) {
                                    @Override
                                    public void visitCode() {
                                        super.visitCode();
                                        super.visitVarInsn(Opcodes.ALOAD, 1);
                                        super.visitMethodInsn(
                                                Opcodes.INVOKESTATIC,
                                                "com/gruppas/skinagent/GruppasSkinRuntime",
                                                "injectLegacyProfile",
                                                "(Ljava/lang/Object;)V",
                                                false
                                        );
                                    }
                                };
                            }
                            return mv;
                        }
                    };
                    cr.accept(cv, 0);
                    return cw.toByteArray();
                } catch (Throwable t) {
                    System.err.println("[GruppasSkinAgent] Transform error: " + t.getMessage());
                    return null;
                }
            }
        });
    }
}
